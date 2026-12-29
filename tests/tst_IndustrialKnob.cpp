// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtTest/QtTest>
#include <QtIndustrialWidgets/IndustrialKnob.h>

#include "ScaleLabelCases.h"
#include "ActionTestUtils.h"
#include "FontDpiTestUtils.h"
#include "FontTestUtils.h"
#include "PrecisionTestUtils.h"
#include "LabelInkTestUtils.h"
#include "SkipTestUtils.h"
#include "TextMetricsTestUtils.h"
#include "internal/FontScale.h"
#include "internal/IndustrialKnobTestAccess.h"
#include "internal/LinearGaugeScale.h"
#include "internal/NumberFormat.h"
#include "internal/RadialGaugeLayout.h"
#include "internal/RasterMargin.h"

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <QtGui/QAccessible>
#include <QtGui/QFontDatabase>
#include <QtGui/QFontInfo>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtCore/QLibraryInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QVersionNumber>

#include <QtWidgets/QApplication>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <functional>
#include <vector>

using namespace QtIndustrialWidgets;

namespace {

// The label texts, boxes and selection the widget computes for its configuration
struct ScaleLabels {
    QFont font;
    std::vector<QString> texts;
    std::vector<internal::LayoutRect> boxes;
    std::vector<internal::LayoutRect> ink;
    internal::RadialScaleLabels selection;
    double minGap{0.0};
};

// #226: the letter spacing after the last character of a text (in the advance that Qt::AlignCenter centres, not in the
// ink), from the metrics
double trailingSpacing(const QString &text, const QFont &font)
{
    QFont plain = font;
    plain.setLetterSpacing(QFont::PercentageSpacing, 100.0);
    if (text.isEmpty() || plain == font) return 0.0;
    const QString last = text.right(1);
    return QFontMetricsF(font).horizontalAdvance(last) - QFontMetricsF(plain).horizontalAdvance(last);
}

// The knob draws a label shifted to the right by half of that spacing, rounded to a device pixel
double trailingSpacingShift(const QString &text, const QFont &font, double dpr)
{
    return std::round(trailingSpacing(text, font) * 0.5 * dpr) / dpr;
}

// The width of the box of a label: that of boundingRect(), at most the advance without the trailing spacing
double labelBoxWidthOf(const QString &text, const QFont &font)
{
    // Kept per text and font: the reference search below asks for the same labels many times
    static std::map<std::pair<QString, QString>, double> widths;
    const std::pair<QString, QString> key(text, font.toString());
    const auto cached = widths.find(key);
    if (cached != widths.end()) return cached->second;
    const QFontMetricsF fm(font);
    const QRectF rect = fm.boundingRect(text);
    const double trailing = trailingSpacing(text, font);
    const double width = trailing == 0.0 ? rect.width() : std::min(rect.width(), fm.horizontalAdvance(text) - trailing);
    return widths.emplace(key, width).first->second;
}

// The labels at a geometry
ScaleLabels scaleLabelsAt(const IndustrialKnob &knob, const internal::KnobScaleGeometry &geometry)
{
    ScaleLabels out;
    out.font = knob.font();
    out.font.setPixelSize(geometry.labelFontPx);
    out.font.setBold(true);
    const QFontMetricsF fm(out.font);
    const bool discrete = knob.mode() == IndustrialKnob::KnobMode::Discrete;
    const int ticks = std::max(1, discrete ? knob.discreteSteps() - 1 : knob.majorTicks());
    std::vector<double> values;
    for (int i = 0; i <= ticks; ++i) {
        values.push_back(knob.minimum() + static_cast<double>(i) / ticks * (knob.maximum() - knob.minimum()));
    }
    const QStringList texts = internal::scaleLabelTexts(values, knob.precision()); // #208: decimals of the whole scale
    for (int i = 0; i <= ticks; ++i) {
        const double frac = static_cast<double>(i) / ticks;
        const QString text = discrete ? QString::number(i + 1) : texts.at(i);
        const QRectF rect = fm.boundingRect(text);
        const internal::LayoutRect box = internal::knobLabelBoxOnDevicePixel(
            geometry, knob.startAngle() + frac * knob.spanAngle(), labelBoxWidthOf(text, out.font), rect.height(),
            knob.devicePixelRatioF());
        // Measured once per text, font and DPR, as the widget keeps them (#170): the box comes from the same metrics
        static std::map<std::pair<QString, QString>, internal::TextInkBox> inks;
        const std::pair<QString, QString> key(text, out.font.toString() + QString::number(knob.devicePixelRatioF()));
        auto cached = inks.find(key);
        if (cached == inks.end()) {
            // Drawn shifted by half of the trailing letter spacing
            internal::TextInkBox measured = internal::measureCenteredTextInk(text, out.font, box.w, box.h, knob.devicePixelRatioF());
            const double shift = trailingSpacingShift(text, out.font, knob.devicePixelRatioF());
            measured.left += shift;
            measured.right += shift;
            cached = inks.emplace(key, measured).first;
        }
        internal::TextInkBox ink = cached->second;
        out.texts.push_back(text);
        out.boxes.push_back(box);
        out.ink.push_back({box.x + box.w * 0.5 + ink.left, box.y + box.h * 0.5 + ink.top, ink.right - ink.left, ink.bottom - ink.top});
    }
    out.minGap = internal::scaleLabelMinGap(fm.height());
    out.selection = internal::layoutRadialScaleLabels(out.boxes, out.minGap);
    return out;
}

std::vector<internal::LayoutRect> drawnInk(const ScaleLabels &labels)
{
    std::vector<internal::LayoutRect> drawn;
    for (int i : labels.selection.drawn) {
        drawn.push_back(labels.ink[static_cast<size_t>(i)]);
    }
    return drawn;
}

// #226: where the value display is visible, the pod with its border and the rasterization margin beyond it
std::optional<internal::LayoutRect> podKeepOutAt(const IndustrialKnob &knob, int width, int height);

namespace reference {
internal::KnobScaleGeometry fittedGeometry(const IndustrialKnob &knob, int width, int height);
} // namespace reference

internal::KnobScaleGeometry drawnGeometryOf(const IndustrialKnob &knob, int width, int height)
{
    return reference::fittedGeometry(knob, width, height);
}

ScaleLabels scaleLabelsOf(const IndustrialKnob &knob)
{
    return scaleLabelsAt(knob, drawnGeometryOf(knob, knob.width(), knob.height()));
}

// The labels of a knob of that size keep the margin from the edge, and the first and last ones are drawn
bool sizeKeepsTheEnds(const IndustrialKnob &knob, int width, int height)
{
    const ScaleLabels labels = scaleLabelsAt(knob, drawnGeometryOf(knob, width, height));
    const std::vector<int> &drawn = labels.selection.drawn;
    const int last = static_cast<int>(labels.boxes.size()) - 1;
    const std::optional<internal::LayoutRect> keepOut = podKeepOutAt(knob, width, height);
    return std::find(drawn.begin(), drawn.end(), 0) != drawn.end() && std::find(drawn.begin(), drawn.end(), last) != drawn.end()
           && internal::knobLabelsInside(drawnInk(labels), width, height, keepOut ? &*keepOut : nullptr);
}

// #226: a width keeps the ends at every height from that of the minimum up: at the height of the minimum, and at the
// height from which the dial no longer grows (its side is the width), as the search of the minimum checks them
bool widthKeepsTheEnds(const IndustrialKnob &knob, int width)
{
    const int lowest = (width * 9 + 7) / 8;
    const int tallest = std::max(lowest, static_cast<int>(std::ceil(width / internal::kKnobSideOfHeight)));
    return sizeKeepsTheEnds(knob, width, lowest) && sizeKeepsTheEnds(knob, width, tallest);
}

// Device pixels that differ between two renders of the same size
QVector<QPoint> differingPixels(const QImage &a, const QImage &b)
{
    QVector<QPoint> out;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            if (a.pixel(x, y) != b.pixel(x, y)) {
                out.push_back(QPoint(x, y));
            }
        }
    }
    return out;
}

QImage renderKnob(IndustrialKnob &knob)
{
    return knob.grab().toImage().convertToFormat(QImage::Format_ARGB32);
}

// The dial as it is drawn, in logical px, from the pixels: its centre from the disc of the knob (the pixels of
// knobColor) and its radius from the ink of the scale (the pixels of scaleColor) farthest from that centre
struct DrawnDial {
    QPointF center;
    double radius{0.0};
    double grip{0.0}; // Half of the extent of what is drawn in knobColor
};

DrawnDial drawnDialOf(IndustrialKnob &knob)
{
    const qreal dpr = knob.devicePixelRatioF();
    knob.setKnobColor(QColor(10, 200, 30));
    const QImage first = renderKnob(knob);
    knob.setKnobColor(QColor(200, 30, 10));
    const QVector<QPoint> disc = differingPixels(first, renderKnob(knob));
    QRect box;
    for (const QPoint &p : disc) {
        box |= QRect(p, QSize(1, 1));
    }
    knob.setScaleColor(QColor(10, 200, 30));
    const QImage scaleFirst = renderKnob(knob);
    knob.setScaleColor(QColor(200, 30, 10));
    const QVector<QPoint> scale = differingPixels(scaleFirst, renderKnob(knob));

    DrawnDial dial;
    dial.center = QPointF(box.x() + box.width() * 0.5, box.y() + box.height() * 0.5) / dpr;
    dial.grip = std::max(box.width(), box.height()) * 0.5 / dpr;
    for (const QPoint &p : scale) {
        dial.radius = std::max(dial.radius, std::hypot((p.x() + 0.5) / dpr - dial.center.x(), (p.y() + 0.5) / dpr - dial.center.y()));
    }
    return dial;
}

// A knob on a screen of another DPR: moving a window to another monitor, with no second monitor in the test
class FakeDprKnob : public IndustrialKnob
{
public:
    using IndustrialKnob::IndustrialKnob;
    double fakeDpr{1.0};

protected:
    int metric(PaintDeviceMetric metric) const override
    {
        if (metric == PdmDevicePixelRatio) {
            return static_cast<int>(std::ceil(fakeDpr));
        }
        if (metric == PdmDevicePixelRatioScaled) {
            return static_cast<int>(fakeDpr * devicePixelRatioFScale());
        }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        // From Qt 6.8 a DPR other than 1 and 2 is read from these two, not from the scaled one
        if (metric == PdmDevicePixelRatioF_EncodedA || metric == PdmDevicePixelRatioF_EncodedB) {
            return encodeMetricF(metric, fakeDpr);
        }
#endif
        return IndustrialKnob::metric(metric);
    }
};

struct LayoutRequests : QObject {
    int count{0};
    bool eventFilter(QObject *, QEvent *event) override
    {
        count += event->type() == QEvent::LayoutRequest ? 1 : 0;
        return false;
    }
};

// The point of the dial at \a angle degrees (0 = 12 o'clock, clockwise)
QPointF dialPoint(const DrawnDial &dial, double angle)
{
    const double rad = angle * M_PI / 180.0;
    return QPointF(dial.center.x() + dial.radius * std::sin(rad), dial.center.y() - dial.radius * std::cos(rad));
}

void sendMouse(IndustrialKnob &knob, QEvent::Type type, const QPointF &point)
{
    const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, point, knob.mapToGlobal(point), button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(&knob, &event);
}

void sendKey(IndustrialKnob &knob, QEvent::Type type, int key, bool autoRepeat)
{
    QKeyEvent event(type, key, Qt::NoModifier, QString(), autoRepeat);
    QCoreApplication::sendEvent(&knob, &event);
}

// The value at \a angle degrees (0 = 12 o'clock, clockwise) of a knob with the default angles
double valueAtAngle(const IndustrialKnob &knob, double angle)
{
    return knob.minimum() + (angle - knob.startAngle()) / knob.spanAngle() * (knob.maximum() - knob.minimum());
}

// The angle of \a value (0 = 12 o'clock, clockwise)
double angleOfValue(const IndustrialKnob &knob, double value)
{
    return knob.startAngle() + (value - knob.minimum()) / (knob.maximum() - knob.minimum()) * knob.spanAngle();
}

// #182: a parent that takes the events the knob passes on
class RecordingParent : public QWidget
{
public:
    int keyPresses{0};
    int mousePresses{0};

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        ++keyPresses;
        event->accept();
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        ++mousePresses;
        event->accept();
    }
};

// Sends one wheel event of \a delta units (120 = one notch) to the knob and returns whether the knob accepted it.
// Qt passes an ignored wheel event from the window system on to the parent; one sent from here goes to the knob only,
// so its acceptance is what is checked
bool sendWheel(IndustrialKnob &knob, int delta)
{
    const QPointF point(knob.width() * 0.5, knob.height() * 0.5);
    QWheelEvent wheel(point, knob.mapToGlobal(point), QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&knob, &wheel);
    return wheel.isAccepted();
}

// Gives \a widget the keyboard focus in its active window
bool focusOn(QWidget &widget)
{
    QWidget *window = widget.window();
    window->show();
    window->activateWindow();
    if (!QTest::qWaitForWindowActive(window)) {
        return false;
    }
    widget.setFocus(Qt::OtherFocusReason);
    return QTest::qWaitFor([&] { return widget.hasFocus(); });
}

// Device pixels of the pointer: those that change with pointerColor(). The value display, drawn in pointerColor() too,
// must be hidden
QVector<QPoint> pointerPixels(IndustrialKnob &knob)
{
    const QColor keep = knob.pointerColor();
    knob.setPointerColor(QColor(10, 200, 30));
    const QImage first = renderKnob(knob);
    knob.setPointerColor(QColor(200, 30, 10));
    const QVector<QPoint> out = differingPixels(first, renderKnob(knob));
    knob.setPointerColor(keep);
    return out;
}

// Distance of the centre of device pixel \a p from \a center, in logical px
double distanceOf(const QPoint &p, const QPointF &center, qreal dpr)
{
    return std::hypot((p.x() + 0.5) / dpr - center.x(), (p.y() + 0.5) / dpr - center.y());
}

// Angle of the centre of device pixel \a p around \a center, in degrees (0 = 12 o'clock, clockwise), in (-180, 180]
double angleOf(const QPoint &p, const QPointF &center, qreal dpr)
{
    return std::atan2((p.x() + 0.5) / dpr - center.x(), center.y() - (p.y() + 0.5) / dpr) * 180.0 / M_PI;
}

// #183: the accessibility events a knob sends while the recorder lives, seen through the test hook: under
// QT_QPA_PLATFORM=offscreen there is no accessibility backend, and Qt drops the events before any update handler
// #241: a shown knob, 0-100, value 50, step 1, with the dial as drawn
struct ActionKnob {
    IndustrialKnob knob;
    DrawnDial dial;

    bool show()
    {
        knob.setRange(0.0, 100.0);
        knob.resize(220, 240);
        knob.show();
        if (!QTest::qWaitForWindowExposed(&knob)) {
            return false;
        }
        dial = drawnDialOf(knob);
        knob.setValue(50.0);
        return dial.radius > 20.0;
    }
    void press(double angle) { sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, angle)); }
    void move(double angle) { sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle)); }
    void release(double angle) { sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, angle)); }
};

// #241: valueChanged(), valueCommitted() and operatorActiveChanged() in the order they come, each with
// isOperatorActive() as read in the slot: "changed 51 (on)", "committed 52 (off)", "active true (on)"
struct ActionLog {
    QStringList lines;
    // The context of the connections: destroyed with the log, it disconnects them, so a signal emitted after the log
    // (by the widget's destructor, which ends an action still running) reaches no dangling lambda
    QObject context;
    explicit ActionLog(IndustrialKnob &knob)
    {
        auto add = [this, &knob](const char *what, const QString &arg) {
            lines << QStringLiteral("%1 %2 (%3)").arg(QLatin1String(what), arg,
                                                     knob.isOperatorActive() ? QStringLiteral("on") : QStringLiteral("off"));
        };
        QObject::connect(&knob, &IndustrialKnob::valueChanged, &context,
                         [add](double v) { add("changed", QString::number(v)); });
        QObject::connect(&knob, &IndustrialKnob::valueCommitted, &context,
                         [add](double v) { add("committed", QString::number(v)); });
        QObject::connect(&knob, &IndustrialKnob::operatorActiveChanged, &context,
                         [add](bool a) { add("active", a ? QStringLiteral("true") : QStringLiteral("false")); });
    }
    QString take() { return std::exchange(lines, {}).join(QStringLiteral("; ")); }
};

class AccessibleEvents
{
public:
    struct Event {
        QAccessible::Event type;
        QObject *object;
        double value;      // ValueChanged
        bool readOnly;     // StateChanged: the readOnly state changed
    };

    explicit AccessibleEvents(IndustrialKnob &knob)
        : m_knob(knob)
    {
        internal::IndustrialKnobTestAccess::setAccessibleObserver(knob, [this](QAccessibleEvent *event) {
            Event e{event->type(), event->object(), 0.0, false};
            if (event->type() == QAccessible::ValueChanged) {
                e.value = static_cast<QAccessibleValueChangeEvent *>(event)->value().toDouble();
            } else if (event->type() == QAccessible::StateChanged) {
                e.readOnly = static_cast<QAccessibleStateChangeEvent *>(event)->changedStates().readOnly;
            }
            m_events.push_back(e);
        });
    }
    ~AccessibleEvents() { internal::IndustrialKnobTestAccess::setAccessibleObserver(m_knob, {}); }
    AccessibleEvents(const AccessibleEvents &) = delete;
    AccessibleEvents &operator=(const AccessibleEvents &) = delete;

    // The events recorded since the last take()
    QList<Event> take() { return std::exchange(m_events, {}); }

private:
    IndustrialKnob &m_knob;
    QList<Event> m_events;
};

double lightness(QRgb p) { return (0.2126 * qRed(p) + 0.7152 * qGreen(p) + 0.0722 * qBlue(p)) / 255.0; }

int colourDistance(QRgb a, const QColor &b)
{
    return std::max({std::abs(qRed(a) - b.red()), std::abs(qGreen(a) - b.green()), std::abs(qBlue(a) - b.blue())});
}

// #226: the minimum of the knob. The configurations measured in the plan of #226: the default one, a four-digit range
// with a unit, two decimals, a long unit whose readout is wider than the 110 px of the former pod at 7 pt, and the
// discrete mode
struct MinimumCase {
    const char *name;
    double minimum;
    double maximum;
    int precision;
    const char *unit;
    int discreteSteps; // 0: continuous
    bool pod = true;   // The value display
    double span = 270.0;
};
const MinimumCase kMinimumCases[] = {
    {"0-100 %", 0.0, 100.0, 0, "%", 0},
    {"0-8000 RPM", 0.0, 8000.0, 0, "RPM", 0},
    {"-1000-1000 bar, 2 decimals", -1000.0, 1000.0, 2, "bar", 0},
    {"-1000-1000 kilopascal, 2 decimals", -1000.0, 1000.0, 2, "kilopascal", 0},
    {"discrete 5", 0.0, 100.0, 0, "%", 5},
};
// The configurations of the table of minima of #226: those above, the four-digit range without the pod, and the full
// turn, where the labels next to 6 o'clock meet the pod
const MinimumCase kTableCases[] = {
    kMinimumCases[0], kMinimumCases[1], kMinimumCases[2], kMinimumCases[3], kMinimumCases[4],
    {"0-8000 RPM, no pod", 0.0, 8000.0, 0, "RPM", 0, false},
    {"0-100 %, full turn", 0.0, 100.0, 0, "%", 0, true, 360.0},
};
// Sizes from minimumSizeHint(): the minimum, one side only, both, and much wider or taller than the proportions of
// the minimum
const QSize kMinimumExtras[] = {QSize(0, 0), QSize(1, 0), QSize(0, 1), QSize(7, 8), QSize(20, 23), QSize(40, 45),
                                QSize(80, 90), QSize(140, 158), QSize(200, 0), QSize(0, 200)};

// The wider font of the #226 tests: FontTest::otherFont() (another family, letter spacing 150 %) without its italic, as
// in the Compass tests: where the family has no italic face Qt synthesizes one, whose ink leaves the box of the metrics
// that the readout is fitted on. Its family, DejaVu Serif, is not installed on macOS, where a family that is not
// installed resolves to the system font, the same as the application font: there it is Times New Roman, the first of
// kKnobTestFamilies that is installed
const char *const kKnobTestFamilies[] = {"DejaVu Serif", "Times New Roman"};
QFont knobTestFont()
{
    QFont f = FontTest::otherFont(QApplication::font());
    f.setItalic(false);
    static const QStringList installed = QFontDatabase::families();
    for (const char *family : kKnobTestFamilies) {
        if (installed.contains(QLatin1String(family))) {
            f.setFamily(QLatin1String(family));
            break;
        }
    }
    return f;
}

// #226: Qt 6.2 leaves the letter spacing out of QFontMetricsF::boundingRect() and tightBoundingRect(), and draws it
// (horizontalAdvance() holds it): with a letter-spaced font the knob measures its labels and its readout narrower than
// they are drawn (docs/widgets.md, known limitation). On Qt 6.2.x the pixel tests of the knob skip the rows of such a
// font: approved by the maintainer, listed in tests/expected_skips.json
bool metricsWithoutLetterSpacing()
{
    return QLibraryInfo::version() < QVersionNumber(6, 3);
}
const char kQt62LetterSpacingSkip[] =
    "Qt 6.2 leaves the letter spacing out of boundingRect() and tightBoundingRect() (#226, docs/widgets.md)";
// #64: Qt 6.2 measures some texts of a bold font narrower with tightBoundingRect() than it draws them, also without
// letter spacing: "-1000.00 bar" in bold DejaVu Sans at 12 px, 85 px against 87 to 88 px of ink (Qt 6.4.2: 87 px, the
// ink the same). The readout is fitted on tightBoundingRect(), so where that leaves too little room it is drawn out of
// the pod border (docs/widgets.md, known limitation; approved by the maintainer for Qt 6.2.x only)
const char kQt62TightBoundsSkip[] =
    "Qt 6.2 measures this readout narrower with tightBoundingRect() than it draws it (#64, docs/widgets.md)";

// #226: whether \a font has the glyphs of \a texts. Where no font is installed (or the font lacks them) Qt draws each
// missing glyph as a box, whose antialiased edges and metrics (no letter spacing, as Qt 6.2) are not those of text:
// there the pixel tests that depend on the shape of the glyphs skip, and the layout is checked through the test hook
// (approved by the maintainer, as for the Compass; listed in tests/expected_skips.json for the configurations without
// fonts)
bool glyphsInFont(const QFont &font, const QStringList &texts)
{
    const QFontMetricsF fm(font);
    for (const QString &text : texts) {
        for (const QChar ch : text) {
            if (!ch.isSpace() && !fm.inFont(ch)) return false;
        }
    }
    return true;
}
const char kNoGlyphsSkip[] = "no glyphs for these texts in this font: drawn as boxes (#226), the layout is checked "
                             "through the test hook";

void configureMinimumCase(IndustrialKnob &knob, const MinimumCase &c, const QString &fontName)
{
    if (fontName == QLatin1String("test font")) knob.setFont(knobTestFont());
    // #64: the application font at 1.5 and 2 times its size (rule (b))
    if (fontName == QLatin1String("1.5x font")) knob.setFont(FontTest::scaledFont(1.5));
    if (fontName == QLatin1String("2x font")) knob.setFont(FontTest::scaledFont(2.0));
    knob.setRange(c.minimum, c.maximum);
    knob.setPrecision(c.precision);
    knob.setUnit(QString::fromLatin1(c.unit));
    if (c.discreteSteps > 0) {
        knob.setMode(IndustrialKnob::KnobMode::Discrete);
        knob.setDiscreteSteps(c.discreteSteps);
    }
    knob.setValueDisplayVisible(c.pod);
    knob.setSpanAngle(c.span);
}

void addMinimumRows()
{
    QTest::addColumn<int>("caseIndex");
    QTest::addColumn<QString>("fontName");
    QTest::addColumn<QSize>("extra");
    for (int i = 0; i < static_cast<int>(std::size(kMinimumCases)); ++i) {
        for (const QString &font : {QStringLiteral("application font"), QStringLiteral("test font"),
                                    QStringLiteral("1.5x font"), QStringLiteral("2x font")}) {
            for (const QSize &extra : kMinimumExtras) {
                const QByteArray name = QStringLiteral("%1, %2, minimum + %3x%4")
                                            .arg(QLatin1String(kMinimumCases[i].name), font)
                                            .arg(extra.width()).arg(extra.height()).toUtf8();
                QTest::newRow(name.constData()) << i << font << extra;
            }
        }
    }
}

// The knob of a row at minimumSizeHint() + extra. False, with the reason, if the minimum is out of the sizes these
// configurations are expected to need (each is below 300 px wide with the fonts of the CI)
bool setUpMinimumRow(IndustrialKnob &knob, int caseIndex, const QString &fontName, const QSize &extra, QString *error)
{
    configureMinimumCase(knob, kMinimumCases[caseIndex], fontName);
    const QSize hint = knob.minimumSizeHint();
    if (hint.width() >= 1024) {
        *error = QStringLiteral("minimumSizeHint() %1 x %2").arg(hint.width()).arg(hint.height());
        return false;
    }
    knob.resize(hint + extra);
    return true;
}

// The readout texts the widest is chosen from (#226): the ends of the range with the unit, or "POS N"
QStringList widestReadoutCandidates(const IndustrialKnob &knob)
{
    if (knob.mode() == IndustrialKnob::KnobMode::Discrete) {
        return {QStringLiteral("POS %1").arg(knob.discreteSteps())};
    }
    QStringList texts;
    for (const double end : {knob.minimum(), knob.maximum()}) {
        texts << QStringLiteral("%1 %2").arg(internal::formatFixed(end, knob.precision()), knob.unit()).trimmed();
    }
    return texts;
}

QFont readoutFontOf(const IndustrialKnob &knob, int pixelSize)
{
    QFont f = knob.font();
    f.setPixelSize(pixelSize);
    f.setBold(true);
    f.setStyleStrategy(QFont::StyleStrategy(f.styleStrategy() | QFont::NoSubpixelAntialias));
    return f;
}

// Width and height of the widest readout ink (Qt metrics) at a pixel size
QSizeF widestReadoutInk(const IndustrialKnob &knob, int pixelSize)
{
    const QFontMetricsF fm(readoutFontOf(knob, pixelSize));
    QSizeF size;
    for (const QString &text : widestReadoutCandidates(knob)) {
        size = size.expandedTo(fm.tightBoundingRect(text).size());
    }
    return size;
}

constexpr double kPodPen = 1.0; // The 1 px border of the pod: the readout stays inside its inner edge
using internal::kRasterMargin;   // the rasterization margin of the widgets (#226, docs/widgets.md)

// The inside of the pod border, where the readout ink goes
QRectF podInterior(const QRectF &pod)
{
    return pod.adjusted(kPodPen * 0.5, kPodPen * 0.5, -kPodPen * 0.5, -kPodPen * 0.5);
}

// The approved width of the pod (#226): 0.65 of the widget width, at least 50 px, and at most 110 px or, for a readout
// wider than that, its ink at 7 pt with the rasterization margin on each side and the border
double expectedPodWidth(const IndustrialKnob &knob, double width)
{
    const int pixelSize7pt = internal::minimumReadoutPixelSize(knob.logicalDpiY());
    const double cap = std::max(110.0, widestReadoutInk(knob, pixelSize7pt).width() + 2.0 * kRasterMargin + kPodPen);
    return std::clamp(width * 0.65, 50.0, cap);
}

// #64: the largest readout font: 11 px times the ratio of the widget font to the application font (rule (b), rounded as
// internal::scalePixelSize()), never below 7 pt
int largestReadoutPixelSize(const IndustrialKnob &knob)
{
    const double scale = FontTest::scaleOfFont(knob.font());
    return std::max(std::max(1, static_cast<int>(std::lround(11.0 * scale))),
                    internal::minimumReadoutPixelSize(knob.logicalDpiY()));
}

// #64: the height of the pod for a readout at a pixel size. The pod keeps the proportions it has for the largest readout
// of the application font (11 px, or 7 pt where that is larger), 22 px high: its height grows with the line height of
// the readout font, rounded up to a whole px, and is never below 22 px
double expectedPodHeight(const IndustrialKnob &knob, int pixelSize)
{
    const int base = std::max(11, internal::minimumReadoutPixelSize(knob.logicalDpiY()));
    const double ratio = QFontMetricsF(readoutFontOf(knob, pixelSize)).height()
                         / QFontMetricsF(readoutFontOf(knob, base)).height();
    return std::max(22.0, std::ceil(22.0 * ratio));
}

// The widest readout at a pixel size fits a pod of that width and of its height (expectedPodHeight()), with the
// rasterization margin
bool readoutFitsAt(const IndustrialKnob &knob, int pixelSize, double podWidth)
{
    const QSizeF ink = widestReadoutInk(knob, pixelSize);
    return ink.width() + 2.0 * kRasterMargin <= podWidth - kPodPen + 1e-9
           && ink.height() + 2.0 * kRasterMargin <= expectedPodHeight(knob, pixelSize) - kPodPen + 1e-9;
}

// The free space around the pod that no label ink enters (#226): its border, and the rasterization margin beyond it,
// as the labels of the Compass keep from its pod
QRectF podKeepOut(const QRectF &pod)
{
    const double out = kPodPen * 0.5 + kRasterMargin;
    return pod.adjusted(-out, -out, out, out);
}

namespace reference {
internal::KnobScaleGeometry fittedGeometryWith(const IndustrialKnob &knob, int width, int height,
                                               const std::optional<internal::LayoutRect> &keepOut);
bool labelsInside(const IndustrialKnob &knob, const internal::KnobScaleGeometry &g, int width, int height,
                  const std::optional<internal::LayoutRect> &keepOut);

// #226, #64: the readout and the pod at a widget size. The readout font is the largest pixel size from
// largestReadoutPixelSize() down to 7 pt at which the widest readout fits the pod, as wide as expectedPodWidth() and as
// high as expectedPodHeight(); where the pod would be higher than 22 px, only if the labels keep out of it at some dial
// radius (option (a) of the plan of #64), otherwise a smaller size. 7 pt where nothing fits
struct Pod {
    int pixelSize{0};
    QRectF rect;
};
QRectF podRectOf(double width, double height, double podWidth, double podHeight)
{
    return QRectF((width - podWidth) * 0.5, height - podHeight - 2.0, podWidth, podHeight);
}
std::optional<internal::LayoutRect> keepOutOf(const QRectF &pod)
{
    const QRectF keepOut = podKeepOut(pod);
    return internal::LayoutRect{keepOut.x(), keepOut.y(), keepOut.width(), keepOut.height()};
}
Pod podAt(const IndustrialKnob &knob, int width, int height)
{
    const int smallest = internal::minimumReadoutPixelSize(knob.logicalDpiY());
    const double podWidth = expectedPodWidth(knob, width);
    for (int pixelSize = largestReadoutPixelSize(knob); pixelSize > smallest; --pixelSize) {
        if (!readoutFitsAt(knob, pixelSize, podWidth)) continue;
        const QRectF pod = podRectOf(width, height, podWidth, expectedPodHeight(knob, pixelSize));
        if (pod.height() <= 22.0) return {pixelSize, pod};
        const std::optional<internal::LayoutRect> keepOut = keepOutOf(pod);
        if (labelsInside(knob, fittedGeometryWith(knob, width, height, keepOut), width, height, keepOut)) {
            return {pixelSize, pod};
        }
    }
    return {smallest, podRectOf(width, height, podWidth, expectedPodHeight(knob, smallest))};
}
} // namespace reference

std::optional<internal::LayoutRect> podKeepOutAt(const IndustrialKnob &knob, int width, int height)
{
    if (!knob.isValueDisplayVisible()) return std::nullopt;
    return reference::keepOutOf(reference::podAt(knob, width, height).rect);
}

// Distance from a point to a rectangle (0 inside)
double distanceToRect(const QPointF &p, const QRectF &r)
{
    const double dx = std::max({r.left() - p.x(), 0.0, p.x() - r.right()});
    const double dy = std::max({r.top() - p.y(), 0.0, p.y() - r.bottom()});
    return std::hypot(dx, dy);
}

constexpr double kTickGap = 4.0; // Between the end of the ticks and the box of a label (as the Compass, #226)
constexpr double kTickCap = 0.8; // The ticks end 0.8 px past the scale radius: round cap of the 1.6 px pen

// #226: the search of the dial radius and of the minimum as they were before their optimisation (e94f528), kept here as
// the reference the optimised search is checked against: the radius from the top in steps of 0.5 px down to half of
// the full one, and at every width both the height of the minimum and the height from which the dial no longer grows
bool pointerVisibleBeyondTheDisc(double radius);

namespace reference {

// #64: the label font of a dial radius: 0.12 of the radius, at most 11 px, both times the ratio of the widget font to
// the application font (rule (b); the cap rounded as internal::scalePixelSize()), and never below 7 px
int labelPixelSize(double radius, double scale)
{
    const int cap = std::max(1, static_cast<int>(std::lround(11.0 * scale)));
    return std::max(7, std::min(static_cast<int>(radius * 0.12 * scale), cap));
}

internal::KnobScaleGeometry geometryOfRadius(const IndustrialKnob &knob, double centerX, double centerY, double radius)
{
    internal::KnobScaleGeometry g = internal::knobGeometryOfRadius(centerX, centerY, radius);
    g.labelFontPx = labelPixelSize(radius, FontTest::scaleOfFont(knob.font()));
    return g;
}

bool labelsInside(const IndustrialKnob &knob, const internal::KnobScaleGeometry &g, int width, int height,
                  const std::optional<internal::LayoutRect> &keepOut)
{
    return internal::knobLabelsInside(drawnInk(scaleLabelsAt(knob, g)), width, height, keepOut ? &*keepOut : nullptr);
}

internal::KnobScaleGeometry fittedGeometry(const IndustrialKnob &knob, int width, int height)
{
    return fittedGeometryWith(knob, width, height, podKeepOutAt(knob, width, height));
}

internal::KnobScaleGeometry fittedGeometryWith(const IndustrialKnob &knob, int width, int height,
                                               const std::optional<internal::LayoutRect> &keepOut)
{
    const auto fits = [&](const internal::KnobScaleGeometry &g) { return labelsInside(knob, g, width, height, keepOut); };
    const internal::KnobScaleGeometry side = internal::knobScaleGeometry(width, height);
    const internal::KnobScaleGeometry full = geometryOfRadius(knob, side.centerX, side.centerY, side.radius);
    if (fits(full)) return full;
    const double smallest = full.radius * internal::kKnobMinimumRadiusRatio;
    for (double radius = std::floor(full.radius * 2.0) * 0.5; radius >= smallest; radius -= 0.5) {
        const internal::KnobScaleGeometry g = geometryOfRadius(knob, full.centerX, full.centerY, radius);
        if (fits(g)) return g;
    }
    return geometryOfRadius(knob, full.centerX, full.centerY, smallest);
}

bool keepsTheEnds(const IndustrialKnob &knob, int width, int height, bool lastRequired)
{
    const ScaleLabels labels = scaleLabelsAt(knob, fittedGeometry(knob, width, height));
    const std::vector<int> &drawn = labels.selection.drawn;
    const auto shown = [&](int i) { return std::find(drawn.begin(), drawn.end(), i) != drawn.end(); };
    const std::optional<internal::LayoutRect> keepOut = podKeepOutAt(knob, width, height);
    return shown(0) && (!lastRequired || shown(static_cast<int>(labels.boxes.size()) - 1))
           && internal::knobLabelsInside(drawnInk(labels), width, height, keepOut ? &*keepOut : nullptr);
}

int minimumWidth(const IndustrialKnob &knob)
{
    constexpr int ceiling = 160;
    constexpr int limit = 4096;
    const int pixelSize7pt = internal::minimumReadoutPixelSize(knob.logicalDpiY());
    const auto readoutFits = [&](int width) {
        return !knob.isValueDisplayVisible() || readoutFitsAt(knob, pixelSize7pt, expectedPodWidth(knob, width));
    };
    const ScaleLabels preferred = scaleLabelsAt(knob, fittedGeometry(knob, ceiling, (ceiling * 9 + 7) / 8));
    const std::vector<int> &drawn = preferred.selection.drawn;
    const bool lastRequired =
        std::find(drawn.begin(), drawn.end(), static_cast<int>(preferred.boxes.size()) - 1) != drawn.end();
    const auto keeps = [&](int width) {
        const int lowest = (width * 9 + 7) / 8;
        const int tallest = std::max(lowest, static_cast<int>(std::ceil(width / internal::kKnobSideOfHeight)));
        return readoutFits(width) && keepsTheEnds(knob, width, lowest, lastRequired)
               && keepsTheEnds(knob, width, tallest, lastRequired)
               && pointerVisibleBeyondTheDisc(fittedGeometry(knob, width, lowest).radius)
               && pointerVisibleBeyondTheDisc(fittedGeometry(knob, width, tallest).radius);
    };
    if (!readoutFits(ceiling)) {
        if (!readoutFits(limit)) return limit;
        int low = ceiling;
        int high = limit;
        while (high - low > 1) {
            const int mid = low + (high - low) / 2;
            (readoutFits(mid) ? high : low) = mid;
        }
        int width = high;
        while (width < limit && !keeps(width)) ++width;
        return width;
    }
    if (!keeps(ceiling)) {
        int width = ceiling + 1;
        while (width < limit && !keeps(width)) ++width;
        return width;
    }
    int width = ceiling;
    while (width > 80 && keeps(width - 1)) --width;
    return width;
}

} // namespace reference

// #226: the regimes of the side of the state mark (stateMarkSide()): 45 % of the cap, the minimum of 12 px, 80 % of the
// cap. The cap is 2 x 0.65 x 0.84 x 0.90 of the dial radius, as paintEvent() draws it
enum class CapRegime { Proportional = 1, Minimum, Maximum };
double capOfRadius(double radius)
{
    return 2.0 * radius * 0.65 * 0.84 * 0.90;
}
bool capInRegime(double cap, CapRegime regime)
{
    switch (regime) {
    case CapRegime::Proportional: return 0.45 * cap >= 12.0;
    case CapRegime::Minimum: return 0.45 * cap < 12.0 && 12.0 <= 0.80 * cap;
    case CapRegime::Maximum: return 0.80 * cap < 12.0;
    }
    return false;
}
// #226 (#243 guarantee): the share of the pointer, by area, that lies beyond the disc of the state mark and one logical
// px of its antialiased edge, as stateMarkStandsOnADiscAtTheCentreOfTheCap counts its pixels. The pointer as paintEvent()
// draws it: from 0.32 to 0.92 of the radius of the cap, of constant width but for a tip 2 px long; the disc 0.59 of the
// side of the mark, 45 % of the cap, at least 12 px, at most 80 %. The width of the pointer cancels out
double pointerShareBeyondTheDisc(double radius)
{
    const double capRadius = capOfRadius(radius) * 0.5;
    const double side = std::min(std::max(0.45 * 2.0 * capRadius, 12.0), 0.80 * 2.0 * capRadius);
    const double edge = side * 0.59 + 1.0;
    const double inner = 0.32 * capRadius;
    const double outer = 0.92 * capRadius;
    const double tip = outer - 2.0;
    double beyond = std::max(0.0, tip - std::max(edge, inner));
    if (edge <= tip) {
        beyond += 1.0;
    } else if (edge < outer) {
        beyond += (outer - edge) * (outer - edge) / 4.0;
    }
    return beyond / ((tip - inner) + 1.0);
}
bool pointerVisibleBeyondTheDisc(double radius)
{
    return 3.0 * pointerShareBeyondTheDisc(radius) >= 1.0 - 1e-12;
}

// The size at the edge of \a regime, at the proportions of minimumSizeHint() (height (9w + 7) / 8), from the test hook:
// for 45 % the smallest width whose cap is in the regime, for the other two the largest. The knob is drawn there (knob
// radius over 5 px, paintEvent()); an invalid size if there is none
QSize sizeOfCapRegime(IndustrialKnob &knob, CapRegime regime)
{
    const bool upwards = regime == CapRegime::Proportional;
    for (int step = 0; step <= 220 - 8; ++step) {
        const int width = upwards ? 8 + step : 220 - step;
        const QSize size(width, (width * 9 + 7) / 8);
        knob.resize(size);
        const double radius = internal::IndustrialKnobTestAccess::layout(knob).geometry.radius;
        if (radius * 0.65 > 5.0 && capInRegime(capOfRadius(radius), regime)) return size;
    }
    return QSize();
}

// Device pixels that differ between two renders with two colours of one property
QVector<QPoint> pixelsOf(IndustrialKnob &knob, const std::function<void(IndustrialKnob &, const QColor &)> &setColor)
{
    setColor(knob, QColor(255, 0, 255));
    const QImage first = renderKnob(knob);
    setColor(knob, QColor(255, 255, 0));
    return differingPixels(first, renderKnob(knob));
}

QString describeRect(const QRectF &r)
{
    return QStringLiteral("x %1-%2, y %3-%4").arg(r.left(), 0, 'f', 2).arg(r.right(), 0, 'f', 2).arg(r.top(), 0, 'f', 2)
        .arg(r.bottom(), 0, 'f', 2);
}

// #226 (a), (c), rule A: the ink of every label drawn leaves at least one device pixel clear of the pod (its rectangle
// with the border), of the drawn end of the ticks, of the edge of the widget and of the ink of every other label. The
// ink: the pixels that differ between two renders that differ only in textColor, each given to the label whose box of
// the metrics is nearest. An empty string, or what is wrong
QString labelPixelsClearOf(IndustrialKnob &knob, const internal::IndustrialKnobTestAccess::Layout &layout)
{
    const double dpr = knob.devicePixelRatioF();
    const double clear = 1.0 / dpr; // One device pixel, in logical px
    const QString where = QStringLiteral("%1x%2: ").arg(knob.width()).arg(knob.height());
    const QRectF pod = layout.pod.adjusted(-kPodPen * 0.5, -kPodPen * 0.5, kPodPen * 0.5, kPodPen * 0.5);
    const QPointF centre(layout.geometry.centerX, layout.geometry.centerY);
    const double tickEnd = layout.geometry.scaleRadius + kTickCap;
    const QVector<QPoint> pixels = pixelsOf(knob, [](IndustrialKnob &k, const QColor &c) { k.setTextColor(c); });
    if (pixels.size() <= 20) return QStringLiteral("no label drawn in textColor");
    if (layout.drawn.empty()) return QStringLiteral("no label drawn");

    // Free space between two rectangles along the axis that separates them (negative: they overlap)
    const auto gap = [](const QRectF &a, const QRectF &b) {
        return std::max({b.left() - a.right(), a.left() - b.right(), b.top() - a.bottom(), a.top() - b.bottom()});
    };
    std::vector<QRectF> ink(layout.drawn.size());
    for (const QPoint &p : pixels) {
        const QRectF square(p.x() / dpr, p.y() / dpr, 1.0 / dpr, 1.0 / dpr);
        size_t nearest = 0;
        double nearestDistance = std::numeric_limits<double>::infinity();
        for (size_t j = 0; j < layout.drawn.size(); ++j) {
            const internal::LayoutRect &box = layout.boxes[static_cast<size_t>(layout.drawn[j])];
            const double d = distanceToRect(square.center(), QRectF(box.x, box.y, box.w, box.h));
            if (d < nearestDistance) {
                nearestDistance = d;
                nearest = j;
            }
        }
        ink[nearest] = ink[nearest].isNull() ? square : ink[nearest].united(square);
        const QString pixel = QStringLiteral("label \"%1\", pixel %2: ")
                                  .arg(layout.texts[static_cast<size_t>(layout.drawn[nearest])], describeRect(square));
        if (layout.podVisible) {
            if (!(gap(square, pod) >= clear - 1e-9)) return where + pixel + QStringLiteral("%1 px from the pod %2")
                                            .arg(gap(square, pod), 0, 'f', 2).arg(describeRect(pod));
        }
        // The nearest point of the pixel to the centre of the dial
        if (!(distanceToRect(centre, square) >= tickEnd + clear - 1e-9)) return where + pixel + QStringLiteral("%1 px from the centre, the ticks end at %2")
                                        .arg(distanceToRect(centre, square), 0, 'f', 2).arg(tickEnd, 0, 'f', 2);
        if (!(square.left() >= clear - 1e-9 && square.top() >= clear - 1e-9
                     && square.right() <= knob.width() - clear + 1e-9 && square.bottom() <= knob.height() - clear + 1e-9)) return where + pixel + QStringLiteral("less than one device pixel from the edge");
    }
    for (size_t j = 0; j < ink.size(); ++j) {
        for (size_t k = j + 1; k < ink.size(); ++k) {
            if (ink[j].isNull() || ink[k].isNull()) continue;
            if (!(gap(ink[j], ink[k]) >= clear - 1e-9)) return where + QStringLiteral("labels \"%1\" (ink %2) and \"%3\" (ink %4) %5 px apart")
                                            .arg(layout.texts[static_cast<size_t>(layout.drawn[j])], describeRect(ink[j]),
                                                 layout.texts[static_cast<size_t>(layout.drawn[k])], describeRect(ink[k]))
                                            .arg(gap(ink[j], ink[k]), 0, 'f', 2);
        }
    }
    return QString();
}

} // namespace

class tst_IndustrialKnob : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void repaintDoesNotMeasureTheLabelsAgain();
    void scaleLabelsFollowThePrecision_data();
    void scaleLabelsFollowThePrecision();
    void textSizeFollowsTheWidgetFont();
    void minimumGrowsWithTheFont();
    void podGrowsWithTheReadout();
    void labelsClearWhereWideAndLow_data();
    void labelsClearWhereWideAndLow();
    void logicalDpiChangeRedrawsTheStaticScale_data();
    void logicalDpiChangeRedrawsTheStaticScale();
    void applicationFontAtAnotherDpi_data();
    void applicationFontAtAnotherDpi();
    void widgetFontAcrossADpiChange_data();
    void widgetFontAcrossADpiChange();
    void fontChangeRefreshesCache();
    void labelsFollowWidgetFont();
    void defaultValues();
    void rangeAndClamping();
    void modes();
    void keyboardInteraction();
    void signalEmission();
    void negativePrecisionAtZeroChangesNothing();
    void renderOffscreen();
    void extremeResizeNoCrash();
    void nanAndInfinityResilience();
    void scaleLabelsKeepMinimumGap_data();
    void scaleLabelsKeepMinimumGap();
    void scaleLabelsStayInsideTheWidget_data();
    void scaleLabelsStayInsideTheWidget();
    void dragOnTheDrawnDialMovesByTheAngle_data();
    void dragOnTheDrawnDialMovesByTheAngle();
    void setValueDuringADragIsHeld();
    void readBackBeforeTheReleaseKeepsTheCommit();
    void setValueDuringAHeldKeyIsHeld();
    void heldValueAtTheEndOfTheAction_data();
    void heldValueAtTheEndOfTheAction();
    void latestHeldValueWinsAndNaNKeepsIt();
    void setRangeDuringADragClampsAndTheDragGoesOn();
    void setModeDuringADragGoesOnFromTheSnappedValue();
    void setDiscreteStepsDuringADragGoesOnFromTheSnappedValue();
    void heldValueIsClampedWhenApplied();
    void heldValueSendsNoAccessibilityEventUntilApplied();
    void operatorActiveSignalsInOrder();
    void setValueFromTheCommitSlotIsApplied();
    void wheelAndAssistiveTechnologyAreNotActions();
    void pressOutsideTheDrawnDialStartsNoDrag();
    void dragCommitsOnceAtTheRelease();
    void keyStepCommitsAtTheRelease();
    void heldKeyCommitsOnceAtTheRelease_data();
    void heldKeyCommitsOnceAtTheRelease();
    void keyAtTheEndDoesNotCommit();
    void pageHomeAndEndKeysCommit();
    void setValueAndSetRangeNeverCommit();
    void setRangeEmitsValueChangedOnlyWhenTheValueChanges();
    void focusOutOrHideEndsTheAction_data();
    void focusOutOrHideEndsTheAction();
    void pageStepFollowsStepUntilSet();
    void clickInTheGapChangesNothing();
    void dragIntoTheGapStopsAtTheNearestEnd();
    void dragPastTheMaximumDoesNotReachZero();
    void dragGoesToTheStep_data();
    void dragGoesToTheStep();
    void minimumSizeHintLimits();
    void minimumSizeKeepsTheEnds_data();
    void minimumSizeKeepsTheEnds();
    void minimumSizeHintMakesRoomForAWideFont();
    void minimumSizeHintMakesRoomForALabelAtTheTop();
    void minimumSizeHintFollowsConfiguration_data();
    void minimumSizeHintFollowsConfiguration();
    void minimumWithTableEqualsReference_data();
    void minimumWithTableEqualsReference();
    void minimumMeasuresEachTextOnce_data();
    void minimumMeasuresEachTextOnce();
    void minimumFormatsEachLabelOnce_data();
    void minimumFormatsEachLabelOnce();
    void minimumTableNotKeptAcrossComputations();
    void dialFollowsTheDrawnLabels_data();
    void dialFollowsTheDrawnLabels();
    void precisionChangesTheLabelsDrawn();
    void labelInkStaysInsideItsMeasure();
    void dprChangeOfAVisibleKnob_data();
    void dprChangeOfAVisibleKnob();
    // #226: the minimum covers the pod, the readout and the gap to the ticks
    void labelsKeepOutOfThePodOnTheLayout_data();
    void labelsKeepOutOfThePodOnTheLayout();
    void labelsKeepAGapFromTheTicksOnTheLayout_data();
    void labelsKeepAGapFromTheTicksOnTheLayout();
    void labelPixelsKeepADevicePixelClear_data();
    void labelPixelsKeepADevicePixelClear();
    void readoutFitsThePodOnTheLayout_data();
    void readoutFitsThePodOnTheLayout();
    void readoutPixelsInsideThePod_data();
    void readoutPixelsInsideThePod();
    void minimumIsTheSmallestSizeTheReadoutFits();
    void fourDigitLabelsAtThreeAndNineOClock();
    void sizeHintCoversTheMinimum();
    void minimumSearchStopsAtItsLimit();
    void minimumGrowsPastTheSizeHintForTheLabels();
    void pointerVisibleBeyondTheDiscFromTheMinimumUp();
    void repaintDoesNotMeasureTheReadoutAgain();
    void searchEqualsTheReference();
    void knobTestFontResolvesToItsFamily();
    void labelInkCentredDespiteTheLetterSpacing_data();
    void labelInkCentredDespiteTheLetterSpacing();

    // #182, PR 2: read-only, value limits, mouse wheel
    void readOnlyIgnoresTheOperatorInput();
    void readOnlyEndsTheRunningAction_data();
    void readOnlyEndsTheRunningAction();
    void stateMarkStandsOnADiscAtTheCentreOfTheCap_data();
    void stateMarkStandsOnADiscAtTheCentreOfTheCap();
    // #243: disabled
    void disabledIgnoresTheOperatorInput();
    void applicationEndsTheActionWithoutACommit_data();
    void applicationEndsTheActionWithoutACommit();
    void disabledStateForAssistiveTechnology();
    void valueLimitsReadWithinTheRange();
    void setValueOutsideTheLimitsIsKept();
    void operatorInputStaysInsideTheLimits();
    void fromOutsideTheLimitsOnlyInwardInputApplies();
    void discreteModeReachesOnlyTheStepsInsideTheLimits();
    void limitsAreHatchedWithStopMarks_data();
    void limitsAreHatchedWithStopMarks();
    void wheelIsOffByDefault();
    void wheelStepsOnlyWithFocus();
    void wheelCountsHalfNotchesTowardsZero();
    void wheelEndsTheRunningAction_data();
    void wheelEndsTheRunningAction();

    // #183: focus and accessibility
    void focusRingIsASolidRingInTextColor_data();
    void focusRingIsASolidRingInTextColor();
    void focusTraversalReachesTheKnob_data();
    void focusTraversalReachesTheKnob();
    void accessibleInterfaceDescribesTheKnob();
    void accessibleNameHasNoFallback();
    void accessibleFocusState();
    void accessibleSetValueIsOperatorInput();
    void accessibleEventsFollowTheValue();
};

void tst_IndustrialKnob::defaultValues()
{
    IndustrialKnob knob;
    QCOMPARE(knob.minimum(), 0.0);
    QCOMPARE(knob.maximum(), 100.0);
    QCOMPARE(knob.value(), 25.0);
    QCOMPARE(knob.mode(), IndustrialKnob::KnobMode::Continuous);
}

void tst_IndustrialKnob::rangeAndClamping()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 50.0);

    // Below minimum
    knob.setValue(-25.0);
    QCOMPARE(knob.value(), 0.0);

    // Above maximum
    knob.setValue(75.0);
    QCOMPARE(knob.value(), 50.0);

    // Valid value
    knob.setValue(25.0);
    QCOMPARE(knob.value(), 25.0);
}

void tst_IndustrialKnob::modes()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setMode(IndustrialKnob::KnobMode::Discrete);
    knob.setDiscreteSteps(5);

    QCOMPARE(knob.mode(), IndustrialKnob::KnobMode::Discrete);
    QCOMPARE(knob.discreteSteps(), 5);

    // In discrete 5 steps over [0, 100], steps are 0, 25, 50, 75, 100
    knob.setValue(22.0);
    QCOMPARE(knob.value(), 25.0);

    knob.setValue(68.0);
    QCOMPARE(knob.value(), 75.0);
}

void tst_IndustrialKnob::keyboardInteraction()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setValue(10.0);
    knob.setStep(5.0);

    QTest::keyClick(&knob, Qt::Key_Up);
    QCOMPARE(knob.value(), 15.0);

    QTest::keyClick(&knob, Qt::Key_Down);
    QCOMPARE(knob.value(), 10.0);
}

void tst_IndustrialKnob::signalEmission()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);

    QSignalSpy spy(&knob, &IndustrialKnob::valueChanged);
    knob.setValue(30.0);
    QCOMPARE(spy.count(), 1);

    // Duplicate value
    knob.setValue(30.0);
    QCOMPARE(spy.count(), 1);
}

// #204 item 1: the precision is clamped to 0 before the comparison, so setPrecision(-1) at precision 0 is no change
void tst_IndustrialKnob::negativePrecisionAtZeroChangesNothing()
{
    PrecisionTest::checkNegativePrecisionAtZero<IndustrialKnob>(true);
}

void tst_IndustrialKnob::renderOffscreen()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setValue(45.0);
    knob.resize(120, 120);

    QPixmap pix(knob.size());
    knob.render(&pix);
    QVERIFY(!pix.isNull());
}

void tst_IndustrialKnob::extremeResizeNoCrash()
{
    IndustrialKnob knob;
    knob.resize(1, 1);
    QPixmap pixSmall(knob.size());
    knob.render(&pixSmall);

    knob.resize(2560, 1440);
    QPixmap pixLarge(knob.size());
    knob.render(&pixLarge);
    QVERIFY(!pixLarge.isNull());
}

void tst_IndustrialKnob::nanAndInfinityResilience()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setValue(50.0);
    QCOMPARE(knob.value(), 50.0);

    // #182: NaN, +Inf and -Inf are rejected with a warning, in both modes: the value and the signals do not move
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (double input : {nan, inf, -inf}) {
        QTest::ignoreMessage(QtWarningMsg, qPrintable(QStringLiteral("IndustrialKnob::setValue: non-finite value %1 ignored")
                                                          .arg(QString::number(input))));
        knob.setValue(input);
        QCOMPARE(knob.value(), 50.0);
    }
    QCOMPARE(changed.count(), 0);
    knob.setMode(IndustrialKnob::KnobMode::Discrete);
    knob.setDiscreteSteps(5);
    knob.setValue(50.0);
    const int afterDiscrete = changed.count();
    for (double input : {nan, inf, -inf}) {
        QTest::ignoreMessage(QtWarningMsg, qPrintable(QStringLiteral("IndustrialKnob::setValue: non-finite value %1 ignored")
                                                          .arg(QString::number(input))));
        knob.setValue(input);
        QCOMPARE(knob.value(), 50.0);
    }
    QCOMPARE(changed.count(), afterDiscrete);

    // Range with NaN/Inf ignored
    knob.setRange(std::numeric_limits<double>::quiet_NaN(), 100.0);
    QCOMPARE(knob.minimum(), 0.0);

    // Offscreen render check
    knob.resize(150, 150);
    QPixmap pix(knob.size());
    knob.render(&pix);
    QVERIFY(!pix.isNull());
}

// #51: the scale labels (value display hidden) are drawn into the static cache with the widget font (family, style, spacing),
// not with the application font: a widget created with another font of the same size draws other
// text pixels. Before #51 the cached text used painter.font() (the application font on a pixmap)
void tst_IndustrialKnob::labelsFollowWidgetFont()
{
    auto make = [](const QFont *font) {
        auto g = std::make_unique<IndustrialKnob>();
        if (font) g->setFont(*font);
        g->setValueDisplayVisible(false);
        g->resize(220, 240);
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
void tst_IndustrialKnob::fontChangeRefreshesCache()
{
    auto make = [](const QFont *font) {
        auto g = std::make_unique<IndustrialKnob>();
        if (font) g->setFont(*font);
        g->resize(220, 240);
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

// #64: rule (b) of #51. The label and readout fonts, read through the test hook, of the default knob at 220 x 240 with
// the application font at 1, 1.5 and 2 times its size: they grow with the font, and with the 2x font they are at least
// 1.5 times as large
void tst_IndustrialKnob::textSizeFollowsTheWidgetFont()
{
    struct Sizes {
        int label;
        int readout;
    };
    const auto sizesWith = [](double factor) {
        IndustrialKnob knob;
        if (factor != 1.0) knob.setFont(FontTest::scaledFont(factor));
        knob.resize(220, 240);
        const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
        return Sizes{layout.geometry.labelFontPx, layout.readoutPixelSize};
    };
    const Sizes one = sizesWith(1.0);
    const Sizes oneHalf = sizesWith(1.5);
    const Sizes two = sizesWith(2.0);
    const QString sizes = QStringLiteral("labels %1 / %2 / %3 px, readout %4 / %5 / %6 px with the font at 1x / 1.5x / 2x")
                              .arg(one.label).arg(oneHalf.label).arg(two.label)
                              .arg(one.readout).arg(oneHalf.readout).arg(two.readout);
    QVERIFY2(one.label > 0 && one.readout > 0, qPrintable(sizes));
    QVERIFY2(oneHalf.label > one.label && two.label >= oneHalf.label, qPrintable(sizes));
    QVERIFY2(oneHalf.readout > one.readout && two.readout >= oneHalf.readout, qPrintable(sizes));
    QVERIFY2(two.label >= 1.5 * one.label && two.readout >= 1.5 * one.readout, qPrintable(sizes));
}

// #64: minimumSizeHint() grows with the widget font: never smaller with a larger font, and larger with the 2x font for
// the default knob (0-100 %), whose readout at the minimum is above 7 pt and needs the room. The other configurations
// are only checked not to shrink: at their minimum the labels and the readout are at their 7 pt (7 px) floors, which
// are not scaled with the font (decision 3 of the plan of #64), so the minimum may stay where it is (0-8000 RPM does).
// The default knob must grow only where the font has the glyphs of its readout (glyphsInFont(), as in the other tests
// of the knob): drawn as boxes, "100 %" at the minimum fits the pod, 57 px wide, only at 10 px whatever the font, so the
// pod stays 22 px high and nothing at the minimum needs more room; there the minimum is only checked not to shrink
void tst_IndustrialKnob::minimumGrowsWithTheFont()
{
    for (const MinimumCase &c : kTableCases) {
        QSize hints[3];
        const char *const fonts[] = {"application font", "1.5x font", "2x font"};
        for (int i = 0; i < 3; ++i) {
            IndustrialKnob knob;
            configureMinimumCase(knob, c, QLatin1String(fonts[i]));
            hints[i] = knob.minimumSizeHint();
        }
        const QString where = QStringLiteral("%1: minimum %2 / %3 / %4 px wide with the font at 1x / 1.5x / 2x")
                                  .arg(QLatin1String(c.name)).arg(hints[0].width()).arg(hints[1].width()).arg(hints[2].width());
        QVERIFY2(hints[1].width() >= hints[0].width() && hints[2].width() >= hints[1].width(), qPrintable(where));
        IndustrialKnob reference;
        configureMinimumCase(reference, c, QStringLiteral("application font"));
        const bool mustGrow = c.name == kTableCases[0].name
                              && glyphsInFont(reference.font(), widestReadoutCandidates(reference));
        QVERIFY2(!mustGrow || hints[2].width() > hints[0].width(), qPrintable(where));
    }
}

// #64: the pod grows with the readout. With the application font it is 22 px high, as before; with a larger widget
// font the readout grows and the pod grows with it, never lower than the line of the readout font
void tst_IndustrialKnob::podGrowsWithTheReadout()
{
    double heights[3] = {};
    int readouts[3] = {};
    const double factors[] = {1.0, 1.5, 2.0};
    for (int i = 0; i < 3; ++i) {
        IndustrialKnob knob;
        if (factors[i] != 1.0) knob.setFont(FontTest::scaledFont(factors[i]));
        knob.resize(220, 240);
        const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
        heights[i] = layout.pod.height();
        readouts[i] = layout.readoutPixelSize;
        const double line = QFontMetricsF(readoutFontOf(knob, layout.readoutPixelSize)).height();
        QVERIFY2(line <= layout.pod.height() - kPodPen,
                 qPrintable(QStringLiteral("font at %1x: readout line %2 px in a pod %3 px high")
                                .arg(factors[i]).arg(line).arg(layout.pod.height())));
    }
    const QString where = QStringLiteral("pod %1 / %2 / %3 px high, readout %4 / %5 / %6 px with the font at 1x / 1.5x / 2x")
                              .arg(heights[0]).arg(heights[1]).arg(heights[2])
                              .arg(readouts[0]).arg(readouts[1]).arg(readouts[2]);
    QVERIFY2(heights[0] == 22.0, qPrintable(where));
    QVERIFY2(heights[1] >= heights[0] && heights[2] >= heights[1], qPrintable(where));
    QVERIFY2(readouts[2] > readouts[0] && heights[2] > heights[0], qPrintable(where));
}

void tst_IndustrialKnob::labelsClearWhereWideAndLow_data()
{
    QTest::addColumn<int>("caseIndex");
    QTest::addColumn<QString>("fontName");
    for (int i : {0, 1}) { // 0-100 %, 0-8000 RPM
        for (const char *font : {"application font", "1.5x font", "2x font"}) {
            QTest::addRow("%s, %s", kMinimumCases[i].name, font) << i << QString::fromLatin1(font);
        }
    }
}

// #44, #64: from minimumSizeHint() up nothing overlaps, also where the widget is wider than the proportions of the
// minimum: at the height of the minimum, every width from the minimum to sizeHint(), and at two heights in between,
// every third width. A wider pod holds a larger readout, and the pod grows with it (#64), so this is where the pod could
// reach labels that the minimum keeps clear. On the layout through the test hook (the ink of every label drawn out of the
// pod with its border and margin, and inside the widget) and on the pixels (rule A, labelPixelsClearOf())
void tst_IndustrialKnob::labelsClearWhereWideAndLow()
{
    QFETCH(int, caseIndex);
    QFETCH(QString, fontName);
    IndustrialKnob knob;
    configureMinimumCase(knob, kMinimumCases[caseIndex], fontName);
    const QSize hint = knob.minimumSizeHint();
    const QSize preferred = knob.sizeHint();
    std::vector<QSize> sizes;
    for (int width = hint.width(); width <= preferred.width(); ++width) sizes.emplace_back(width, hint.height());
    for (int third : {1, 2}) {
        const int height = hint.height() + (preferred.height() - hint.height()) * third / 3;
        if (height == hint.height()) continue;
        for (int width = hint.width(); width <= preferred.width(); width += 3) sizes.emplace_back(width, height);
    }
    QVERIFY(sizes.size() > 10);
    for (const QSize &size : sizes) {
        knob.resize(size);
        const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
        const QString where = QStringLiteral("%1x%2 (minimum %3x%4): ").arg(size.width()).arg(size.height())
                                  .arg(hint.width()).arg(hint.height());
        const QRectF keepOut = podKeepOut(layout.pod);
        for (int i : layout.drawn) {
            const internal::LayoutRect &ink = layout.ink[static_cast<size_t>(i)];
            const QRectF r(ink.x, ink.y, ink.w, ink.h);
            QVERIFY2(!r.intersects(keepOut) && internal::knobLabelInside(ink, size.width(), size.height()),
                     qPrintable(where + QStringLiteral("label \"%1\" ink %2, pod with border and margin %3")
                                            .arg(layout.texts[static_cast<size_t>(i)], describeRect(r), describeRect(keepOut))));
        }
        const QString error = labelPixelsClearOf(knob, layout);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
}

void tst_IndustrialKnob::logicalDpiChangeRedrawsTheStaticScale_data()
{
    FontDpi::addScreens();
}

// #64: the static scale (the pixmap of the ticks, the labels and the pod) depends on the logical DPI: the pod is as wide
// as the widest readout at 7 pt, which is more pixels at a higher DPI (#226), and the label and readout fonts follow the
// font scale, measured at that DPI (#227). A knob drawn at 96 DPI and then moved to a screen of another logical DPI, at
// the same size and device pixel ratio, draws itself as one created there. The application font and a readout wider
// than the 110 px of the pod at 7 pt, where the pod width depends on the DPI
void tst_IndustrialKnob::logicalDpiChangeRedrawsTheStaticScale()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    const FontDpi::Case<IndustrialKnob> c{"-1000-1000 kilopascal, 2 decimals", QSize(400, 450), [](IndustrialKnob &k) {
                                              k.setRange(-1000.0, 1000.0);
                                              k.setPrecision(2);
                                              k.setUnit(QStringLiteral("kilopascal"));
                                          }};
    std::vector<std::unique_ptr<QWidget>> windows;
    auto *moved = FontDpi::makeWidget(windows, c, dpr, 96, nullptr);
    QVERIFY(QTest::qWaitForWindowExposed(moved->window()));
    (void)moved->minimumSizeHint();
    (void)FontTest::render(*moved);
    moved->fakeDpi = dpi;
    QCOMPARE(moved->logicalDpiY(), dpi);
    moved->repaint();
    auto *fresh = FontDpi::makeWidget(windows, c, dpr, dpi, nullptr);
    FontDpi::compareWidgets(*fresh, *moved, QStringLiteral("%1, drawn at 96 DPI, then at %2").arg(QLatin1String(c.name)).arg(dpi));
}

// #227, #64: the knob sizes its texts by the ratio of its font to the application font at its own logical DPI
static std::vector<FontDpi::Case<IndustrialKnob>> fontDpiCases()
{
    return {
        {"default", QSize(220, 240), [](IndustrialKnob &k) { k.setValue(35.0); }},
        {"0-8000 RPM", QSize(160, 180),
         [](IndustrialKnob &k) {
             k.setRange(0.0, 8000.0);
             k.setUnit(QStringLiteral("RPM"));
             k.setValue(2400.0);
         }},
    };
}

void tst_IndustrialKnob::applicationFontAtAnotherDpi_data()
{
    FontDpi::addScreens();
}

void tst_IndustrialKnob::applicationFontAtAnotherDpi()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    FontDpi::checkApplicationFontAtDpi(fontDpiCases(), dpr, dpi);
}

void tst_IndustrialKnob::widgetFontAcrossADpiChange_data()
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

void tst_IndustrialKnob::widgetFontAcrossADpiChange()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    QFETCH(double, factor);
    const QFont font = factor == 0.0 ? FontTest::otherFont(QApplication::font()) : FontTest::scaledFont(factor);
    FontDpi::checkWidgetFontAcrossDpiChange(fontDpiCases(), dpr, dpi, &font);
}

void tst_IndustrialKnob::scaleLabelsStayInsideTheWidget_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("height");
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("discreteSteps"); // 0: continuous

    struct Size { int w; int h; };
    struct Range { const char *name; double minimum; double maximum; };
    for (const Size size : {Size{80, 90}, Size{100, 112}, Size{120, 135}, Size{160, 180}, Size{220, 240}, Size{300, 330}, Size{400, 300}}) {
        for (const Range &r : {Range{"0-100", 0.0, 100.0}, Range{"0-8000", 0.0, 8000.0}, Range{"-1000-1000", -1000.0, 1000.0},
                               Range{"0-100000", 0.0, 100000.0}, Range{"0-10000000", 0.0, 10000000.0}}) {
            QTest::addRow("%dx%d, %s", size.w, size.h, r.name) << size.w << size.h << r.minimum << r.maximum << 0;
        }
        for (int steps : {5, 12}) {
            QTest::addRow("%dx%d, discrete %d", size.w, size.h, steps) << size.w << size.h << 0.0 << 100.0 << steps;
        }
    }
}

// #170: the rule of #44: from minimumSizeHint() up no scale label reaches the edge of the widget, where it would
// be cut. All the ink of the labels, from two renders that differ only in textColor
void tst_IndustrialKnob::scaleLabelsStayInsideTheWidget()
{
    QFETCH(int, width);
    QFETCH(int, height);
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, discreteSteps);

    IndustrialKnob knob;
    knob.setRange(minimum, maximum);
    if (discreteSteps > 0) {
        knob.setMode(IndustrialKnob::KnobMode::Discrete);
        knob.setDiscreteSteps(discreteSteps);
    }
    knob.resize(width, height);
    if (width < knob.minimumSizeHint().width() || height < knob.minimumSizeHint().height()) {
        return; // below the supported size the rule does not apply
    }

    knob.setTextColor(QColor(255, 0, 255));
    const QImage first = renderKnob(knob);
    knob.setTextColor(QColor(255, 255, 0));
    const QVector<QPoint> ink = differingPixels(first, renderKnob(knob));
    QVERIFY(ink.size() > 20);
    // The margin of 1 logical px, counted on whole device pixels, as the ink is measured
    const int margin = static_cast<int>(std::ceil(knob.devicePixelRatioF()));
    int onEdge = 0;
    for (const QPoint &p : ink) {
        onEdge += (p.x() < margin || p.y() < margin || p.x() >= first.width() - margin || p.y() >= first.height() - margin) ? 1 : 0;
    }
    QVERIFY2(onEdge == 0, qPrintable(QStringLiteral("%1 pixels of label ink in the margin of the widget").arg(onEdge)));
}

void tst_IndustrialKnob::dragOnTheDrawnDialMovesByTheAngle_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("height");
    QTest::addColumn<double>("maximum");
    struct Size { int w; int h; };
    for (const Size size : {Size{220, 240}, Size{160, 180}, Size{400, 300}, Size{300, 400}}) {
        QTest::addRow("%dx%d, 0-100", size.w, size.h) << size.w << size.h << 100.0;
        QTest::addRow("%dx%d, 0-10000000", size.w, size.h) << size.w << size.h << 10000000.0;
    }
}

// #170, #182: a press changes nothing; the drag that follows moves the value by the angle the pointer moves around
// the dial that is drawn. The points are taken from the pixels of the dial, not from its formulas: on its rim, away
// from the angle of the value. 1.5 px across the radius covers the centre measured
void tst_IndustrialKnob::dragOnTheDrawnDialMovesByTheAngle()
{
    QFETCH(int, width);
    QFETCH(int, height);
    QFETCH(double, maximum);

    IndustrialKnob knob;
    knob.setRange(0.0, maximum);
    knob.setStep(maximum / 100000.0);
    knob.setPrecision(0);
    knob.setValueDisplayVisible(false);
    knob.resize(width, height);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));

    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);
    const double tolerance = maximum * (1.5 / dial.radius * 180.0 / M_PI) / knob.spanAngle();
    struct Drag { double press; double to; };
    for (const Drag drag : {Drag{-90.0, -45.0}, Drag{-45.0, 45.0}, Drag{90.0, 0.0}, Drag{45.0, -90.0}}) {
        knob.setValue(maximum * 0.5); // At 0 degrees: every press is away from the value
        QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
        QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
        sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, drag.press));
        QCOMPARE(knob.value(), maximum * 0.5);
        QCOMPARE(changed.count(), 0);
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, (drag.press + drag.to) * 0.5));
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, drag.to));
        const double expected = maximum * 0.5 + maximum * (drag.to - drag.press) / knob.spanAngle();
        QVERIFY2(std::abs(knob.value() - expected) <= tolerance,
                 qPrintable(QStringLiteral("drag %1 -> %2: value %3, expected %4 +/- %5 (dial at %6, %7, radius %8)")
                                .arg(drag.press).arg(drag.to).arg(knob.value()).arg(expected).arg(tolerance)
                                .arg(dial.center.x()).arg(dial.center.y()).arg(dial.radius)));
        sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, drag.to));
        QCOMPARE(committed.count(), 1);
        QCOMPARE(committed.at(0).at(0).toDouble(), knob.value());
    }
}

// #182: a press counts only on the dial as it is drawn, within the radius of its scale geometry. Outside it, on the
// side of the labels, a press and a drag change nothing; inside it they do
void tst_IndustrialKnob::pressOutsideTheDrawnDialStartsNoDrag()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setStep(0.01);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);
    // dial.radius is the ink of the ticks, at 0.92 of the radius of the geometry: 1.2 times it is outside the dial
    const auto pointAt = [&](double angle, double radius) {
        const double rad = angle * M_PI / 180.0;
        return QPointF(dial.center.x() + radius * std::sin(rad), dial.center.y() - radius * std::cos(rad));
    };
    const QPointF outside = pointAt(90.0, dial.radius * 1.2);
    QVERIFY(QRectF(knob.rect()).contains(outside));

    knob.setValue(50.0);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
    sendMouse(knob, QEvent::MouseButtonPress, outside);
    sendMouse(knob, QEvent::MouseMove, pointAt(45.0, dial.radius * 0.8));
    sendMouse(knob, QEvent::MouseMove, pointAt(0.0, dial.radius * 0.8));
    sendMouse(knob, QEvent::MouseButtonRelease, pointAt(0.0, dial.radius * 0.8));
    QCOMPARE(knob.value(), 50.0);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(committed.count(), 0);

    // The same drag from inside the dial moves the value by the angle: -90 degrees of 270 on 0-100
    sendMouse(knob, QEvent::MouseButtonPress, pointAt(90.0, dial.radius * 0.8));
    sendMouse(knob, QEvent::MouseMove, pointAt(45.0, dial.radius * 0.8));
    sendMouse(knob, QEvent::MouseMove, pointAt(0.0, dial.radius * 0.8));
    sendMouse(knob, QEvent::MouseButtonRelease, pointAt(0.0, dial.radius * 0.8));
    QVERIFY2(std::abs(knob.value() - (50.0 - 100.0 / 3.0)) < 1.0, qPrintable(QString::number(knob.value())));
    QCOMPARE(committed.count(), 1);
}

// #182: valueChanged() at every move of a drag, valueCommitted() once at the release, and none for a drag that
// ends on the value it started from
void tst_IndustrialKnob::dragCommitsOnceAtTheRelease()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setStep(0.01);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);

    knob.setValue(50.0);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
    for (double angle : {30.0, 60.0, 90.0}) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle));
    }
    QCOMPARE(changed.count(), 3);
    QCOMPARE(committed.count(), 0);
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committed.at(0).at(0).toDouble(), knob.value());
    QVERIFY2(std::abs(knob.value() - 83.3) < 1.0, qPrintable(QString::number(knob.value())));

    // Away and back to where it started: changes, but nothing to commit
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 90.0));
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 60.0));
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 90.0));
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    QCOMPARE(changed.count(), 5);
    QCOMPARE(committed.count(), 1);
}

// #182: a single key step changes the value at the press and commits it at the release
void tst_IndustrialKnob::keyStepCommitsAtTheRelease()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setValue(50.0);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);

    sendKey(knob, QEvent::KeyPress, Qt::Key_Up, false);
    QCOMPARE(knob.value(), 51.0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(committed.count(), 0);
    sendKey(knob, QEvent::KeyRelease, Qt::Key_Up, false);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committed.at(0).at(0).toDouble(), 51.0);

    QTest::keyClick(&knob, Qt::Key_Left);
    QCOMPARE(knob.value(), 50.0);
    QCOMPARE(committed.count(), 2);
    QCOMPARE(committed.at(1).at(0).toDouble(), 50.0);
}

void tst_IndustrialKnob::heldKeyCommitsOnceAtTheRelease_data()
{
    QTest::addColumn<bool>("releasePairs");
    QTest::newRow("press and release pairs (xcb)") << true;
    QTest::newRow("presses only (Windows, macOS)") << false;
}

// #182: a held key steps at each auto-repeat and commits once, at the release that is not an auto-repeat
void tst_IndustrialKnob::heldKeyCommitsOnceAtTheRelease()
{
    QFETCH(bool, releasePairs);

    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setValue(50.0);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);

    sendKey(knob, QEvent::KeyPress, Qt::Key_Up, false);
    for (int i = 0; i < 3; ++i) {
        if (releasePairs) {
            sendKey(knob, QEvent::KeyRelease, Qt::Key_Up, true);
        }
        sendKey(knob, QEvent::KeyPress, Qt::Key_Up, true);
    }
    QCOMPARE(knob.value(), 54.0);
    QCOMPARE(changed.count(), 4);
    QCOMPARE(committed.count(), 0);
    sendKey(knob, QEvent::KeyRelease, Qt::Key_Up, false);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committed.at(0).at(0).toDouble(), 54.0);
}

// #182: a key that changes nothing (at an end) commits nothing
void tst_IndustrialKnob::keyAtTheEndDoesNotCommit()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setValue(100.0);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
    for (int key : {Qt::Key_Up, Qt::Key_Right, Qt::Key_PageUp, Qt::Key_End}) {
        QTest::keyClick(&knob, static_cast<Qt::Key>(key));
    }
    QCOMPARE(knob.value(), 100.0);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(committed.count(), 0);
}

// #182: PageUp/PageDown move by pageStep(), Home/End go to the ends, each committed at its release
void tst_IndustrialKnob::pageHomeAndEndKeysCommit()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setStep(2.0);
    knob.setValue(50.0);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
    struct Step { Qt::Key key; double value; };
    int commits = 0;
    for (const Step step : {Step{Qt::Key_PageUp, 60.0}, Step{Qt::Key_PageDown, 50.0}, Step{Qt::Key_Home, 0.0},
                            Step{Qt::Key_End, 100.0}}) {
        QTest::keyClick(&knob, step.key);
        QCOMPARE(knob.value(), step.value);
        QCOMPARE(committed.count(), ++commits);
        QCOMPARE(committed.last().at(0).toDouble(), step.value);
    }
}

// #182: setValue() and the clamping of setRange() emit valueChanged() but never valueCommitted()
void tst_IndustrialKnob::setValueAndSetRangeNeverCommit()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
    knob.setValue(70.0);
    knob.setRange(0.0, 50.0);
    QCOMPARE(knob.value(), 50.0);
    QVERIFY(changed.count() >= 2);
    QCOMPARE(committed.count(), 0);
}

// #204 item 9: setRange() emits valueChanged() only when the range clamps the value, as IndustrialSlider does with
// setpointChanged(); a range that keeps the value emits rangeChanged() alone
void tst_IndustrialKnob::setRangeEmitsValueChangedOnlyWhenTheValueChanges()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setValue(50.0);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    QSignalSpy ranges(&knob, &IndustrialKnob::rangeChanged);

    knob.setRange(0.0, 200.0);
    QCOMPARE(knob.value(), 50.0);
    QCOMPARE(ranges.count(), 1);
    QCOMPARE(changed.count(), 0);

    knob.setRange(0.0, 40.0);
    QCOMPARE(knob.value(), 40.0);
    QCOMPARE(ranges.count(), 2);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.last().at(0).toDouble(), 40.0);
}

void tst_IndustrialKnob::focusOutOrHideEndsTheAction_data()
{
    QTest::addColumn<bool>("drag");
    QTest::addColumn<bool>("hide");
    QTest::newRow("drag, focus out") << true << false;
    QTest::newRow("drag, hide") << true << true;
    QTest::newRow("held key, focus out") << false << false;
    QTest::newRow("held key, hide") << false << true;
}

// #182: a drag or a held key that loses the focus or the window ends there and commits once; the release that
// comes later, and the moves before it, do nothing
void tst_IndustrialKnob::focusOutOrHideEndsTheAction()
{
    QFETCH(bool, drag);
    QFETCH(bool, hide);

    IndustrialKnob knob;
    // A focused widget that is hidden also loses the focus, so the hide rows use a knob that never has it: there
    // only the hide can end the action
    if (hide) {
        knob.setFocusPolicy(Qt::NoFocus);
    }
    knob.setRange(0.0, 100.0);
    knob.setStep(0.01);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);
    knob.setValue(50.0);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);

    if (drag) {
        sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 45.0));
    } else {
        sendKey(knob, QEvent::KeyPress, Qt::Key_PageUp, false);
        sendKey(knob, QEvent::KeyPress, Qt::Key_PageUp, true);
    }
    const double moved = knob.value();
    QVERIFY(moved > 50.0);
    QCOMPARE(committed.count(), 0);

    if (hide) {
        QVERIFY(ActionTest::hideWithoutFocus(knob));
    } else {
        QFocusEvent focusOut(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
        QCoreApplication::sendEvent(&knob, &focusOut);
    }
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committed.at(0).at(0).toDouble(), moved);

    if (drag) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 90.0));
        QCOMPARE(knob.value(), moved);
        sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    } else {
        sendKey(knob, QEvent::KeyRelease, Qt::Key_PageUp, false);
    }
    QCOMPARE(committed.count(), 1);
}

// #182: pageStep() is 5 x step() until it is set, keeps its value when step() changes, and follows step() again after
// resetPageStep(). Non-finite and non-positive values are ignored
void tst_IndustrialKnob::pageStepFollowsStepUntilSet()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    QCOMPARE(knob.pageStep(), 5.0);
    knob.setStep(2.0);
    QCOMPARE(knob.pageStep(), 10.0);

    QSignalSpy appearance(&knob, &IndustrialKnob::appearanceChanged);
    knob.setPageStep(3.0);
    QCOMPARE(knob.pageStep(), 3.0);
    QCOMPARE(appearance.count(), 1);
    knob.setPageStep(3.0);
    QCOMPARE(appearance.count(), 1);
    for (double invalid : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        knob.setPageStep(invalid);
        QCOMPARE(knob.pageStep(), 3.0);
    }
    QCOMPARE(appearance.count(), 1);

    knob.setValue(50.0);
    QTest::keyClick(&knob, Qt::Key_PageUp);
    QCOMPARE(knob.value(), 53.0);
    knob.setStep(4.0);
    QCOMPARE(knob.pageStep(), 3.0);

    const int before = appearance.count();
    knob.resetPageStep();
    QCOMPARE(knob.pageStep(), 20.0);
    QCOMPARE(appearance.count(), before + 1);
    QTest::keyClick(&knob, Qt::Key_PageDown);
    QCOMPARE(knob.value(), 33.0);
}

// #175: a press below the dial, between the two ends of the 270 degrees scale, changes nothing and starts no drag
void tst_IndustrialKnob::clickInTheGapChangesNothing()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setStep(0.01);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);

    knob.setValue(50.0);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    for (double angle : {137.0, 150.0, 170.0, 190.0, 210.0, 223.0}) {
        sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, angle));
        QCOMPARE(knob.value(), 50.0);
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 120.0));
        QCOMPARE(knob.value(), 50.0);
        sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 120.0));
        QCOMPARE(knob.value(), 50.0);
    }
    QCOMPARE(changed.count(), 0);

    // The press that follows, on the scale, still works
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
    QVERIFY(std::abs(knob.value() - 50.0) < 1.0);
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 90.0));
    QVERIFY2(std::abs(knob.value() - 83.3) < 1.0, qPrintable(QString::number(knob.value())));
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
}

// #175: from either end, on both sides of the middle of the gap, the value stays at the end the drag reached
void tst_IndustrialKnob::dragIntoTheGapStopsAtTheNearestEnd()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setStep(0.01);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);

    // #182: the drag is relative, so the value is set first and the press is at its angle
    knob.setValue(valueAtAngle(knob, 120.0));
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 120.0));
    QVERIFY(knob.value() > 90.0);
    for (double angle : {137.0, 150.0, 170.0, 190.0, 210.0, 223.0}) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle));
        QVERIFY2(knob.value() == 100.0, qPrintable(QStringLiteral("angle %1: %2").arg(angle).arg(knob.value())));
    }
    // Back on the scale the way it came, the value follows the pointer again
    for (double angle : {170.0, 137.0, 120.0}) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle));
    }
    QVERIFY2(std::abs(knob.value() - 94.4) < 1.0, qPrintable(QString::number(knob.value())));
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 120.0));

    knob.setValue(valueAtAngle(knob, -120.0));
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, -120.0));
    QVERIFY(knob.value() < 10.0);
    for (double angle : {-137.0, -150.0, -170.0, 170.0, 150.0, 137.0}) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle));
        QVERIFY2(knob.value() == 0.0, qPrintable(QStringLiteral("angle %1: %2").arg(angle).arg(knob.value())));
    }
    for (double angle : {170.0, -150.0, -120.0}) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle));
    }
    QVERIFY2(std::abs(knob.value() - 5.6) < 1.0, qPrintable(QString::number(knob.value())));
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, -120.0));
}

// #175: past the maximum, across the gap and on along the scale, the value stays at the maximum. In steps or with a
// single jump over the gap, as a fast mouse does. It moves again only when the pointer is back on the end it holds
void tst_IndustrialKnob::dragPastTheMaximumDoesNotReachZero()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setStep(0.01);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);

    // #182: the drag is relative, so the value is set first and the press is at its angle
    knob.setValue(valueAtAngle(knob, 130.0));
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 130.0));
    const double start = knob.value();
    QVERIFY(start > 95.0);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    // In one jump over the gap
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, -120.0));
    QCOMPARE(knob.value(), 100.0);
    // On along the scale, then along the whole of it and back on the maximum
    for (double angle : {-90.0, -45.0, 0.0, 45.0, 90.0, 130.0}) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle));
        QVERIFY2(knob.value() == 100.0, qPrintable(QStringLiteral("angle %1: %2").arg(angle).arg(knob.value())));
    }
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 134.0));
    QCOMPARE(knob.value(), 100.0);
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 136.0));
    QCOMPARE(knob.value(), 100.0);
    // One full turn: the pointer is on the maximum again and the way back along the scale moves the value
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 90.0));
    QVERIFY2(std::abs(knob.value() - 83.3) < 1.0, qPrintable(QString::number(knob.value())));
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    for (const QList<QVariant> &signal : changed) {
        QVERIFY2(signal.at(0).toDouble() > 80.0, qPrintable(signal.at(0).toString()));
    }

    // The same past the minimum, the other way round
    knob.setValue(valueAtAngle(knob, -130.0));
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, -130.0));
    QVERIFY(knob.value() < 5.0);
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 120.0));
    QCOMPARE(knob.value(), 0.0);
    for (double angle : {90.0, 45.0, 0.0, -45.0, -90.0, -130.0, -134.0, -136.0}) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle));
        QVERIFY2(knob.value() == 0.0, qPrintable(QStringLiteral("angle %1: %2").arg(angle).arg(knob.value())));
    }
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, -90.0));
    QVERIFY2(std::abs(knob.value() - 16.7) < 1.0, qPrintable(QString::number(knob.value())));
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, -90.0));
}

// #170: the limits of minimumSizeHint(): not below the former fixed 80 x 90. #226: above the 160 x 180 of sizeHint()
// where the readout needs it, up to the search limit of 4096 px, and sizeHint() is never smaller
void tst_IndustrialKnob::minimumSizeHintLimits()
{
    IndustrialKnob knob;
    // With the application font of the CI, DejaVu Sans 9 pt, the minimum measured at each DPR of ctest (#226: with the
    // pod, a third of the pointer visible beyond the disc of the state mark fixes it). With another font (no font
    // installed: box glyphs) the minimum is the smallest width, from 80 px, at which the readout fits the pod at 7 pt,
    // the labels keep the ends and a third of the pointer stays visible, at both heights
    const bool dejaVu = QFontInfo(QApplication::font()).family() == QLatin1String("DejaVu Sans");
    const QSize minimum = knob.minimumSizeHint();
    const double dpr = knob.devicePixelRatioF();
    // Measured with DejaVu Sans on Linux (Qt 6.2.4 and later) and on Windows (installed by #274), where the same font
    // gives another minimum, in the CI probe of #226 (run 46896525631)
#ifdef Q_OS_WIN
    const std::map<double, QSize> dejaVuMinimum = {
        {1.0, QSize(88, 99)}, {1.25, QSize(89, 101)}, {1.5, QSize(88, 99)}, {2.0, QSize(87, 98)}};
#else
    const std::map<double, QSize> dejaVuMinimum = {
        {1.0, QSize(86, 97)}, {1.25, QSize(88, 99)}, {1.5, QSize(88, 99)}, {2.0, QSize(87, 98)}};
#endif
    if (dejaVu && dejaVuMinimum.count(dpr) != 0) {
        QCOMPARE(minimum, dejaVuMinimum.at(dpr));
    } else {
        const int pixelSize7pt = internal::minimumReadoutPixelSize(knob.logicalDpiY());
        const auto fits = [&](int width) {
            const int lowest = (width * 9 + 7) / 8;
            const int tallest = std::max(lowest, static_cast<int>(std::ceil(width / internal::kKnobSideOfHeight)));
            return readoutFitsAt(knob, pixelSize7pt, expectedPodWidth(knob, width)) && widthKeepsTheEnds(knob, width)
                   && pointerVisibleBeyondTheDisc(reference::fittedGeometry(knob, width, lowest).radius)
                   && pointerVisibleBeyondTheDisc(reference::fittedGeometry(knob, width, tallest).radius);
        };
        const QString where = QStringLiteral("%1: minimum %2 x %3: ")
                                  .arg(QFontInfo(QApplication::font()).family()).arg(minimum.width()).arg(minimum.height());
        QVERIFY2(minimum.width() >= 80 && minimum.height() == (minimum.width() * 9 + 7) / 8,
                 qPrintable(where + QStringLiteral("not at least 80 x 90 in the proportions")));
        QVERIFY2(fits(minimum.width()), qPrintable(where + QStringLiteral("the readout or the labels do not fit")));
        QVERIFY2(minimum.width() == 80 || !fits(minimum.width() - 1),
                 qPrintable(where + QStringLiteral("they fit at %1").arg(minimum.width() - 1)));
        qInfo("%s", qPrintable(where + QStringLiteral("not DejaVu Sans, checked on its properties")));
    }
    QCOMPARE(knob.sizeHint(), minimum.expandedTo(QSize(160, 180)));
    for (double span : {180.0, 270.0, 360.0}) {
        for (double maximum : {1.0, 100.0, 1e7, 1e15, 1e30}) {
            for (int precision : {0, 6}) {
                IndustrialKnob other;
                other.setRange(0.0, maximum);
                other.setPrecision(precision);
                other.setSpanAngle(span);
                const QSize hint = other.minimumSizeHint();
                QCOMPARE(other.sizeHint(), hint.expandedTo(QSize(160, 180)));
                QVERIFY2(hint.width() >= 80 && hint.width() <= 4096 && hint.height() == (hint.width() * 9 + 7) / 8,
                         qPrintable(QStringLiteral("span %1, 0-%2, precision %3: %4 x %5")
                                        .arg(span).arg(maximum).arg(precision).arg(hint.width()).arg(hint.height())));
            }
        }
    }
    // On a full turn the first and last labels lie on each other, at every size: the first one is enough. Without the
    // pod: with it, the labels next to 6 o'clock keep out of it (#226) and take the minimum to 82 x 93
    IndustrialKnob turn;
    turn.setSpanAngle(360.0);
    turn.setValueDisplayVisible(false);
    if (dejaVu) QCOMPARE(turn.minimumSizeHint(), QSize(80, 90));
}

void tst_IndustrialKnob::minimumSizeKeepsTheEnds_data()
{
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("discreteSteps"); // 0: continuous mode
    struct Range { const char *name; double min; double max; };
    for (const Range &r : {Range{"0-100", 0.0, 100.0}, Range{"0-8000", 0.0, 8000.0}, Range{"-1000-1000", -1000.0, 1000.0},
                           Range{"0-100000", 0.0, 100000.0}, Range{"0-1000000", 0.0, 1000000.0},
                           Range{"0-10000000", 0.0, 10000000.0}}) {
        QTest::addRow("%s", r.name) << r.min << r.max << 0;
    }
    for (int steps : {5, 12, 41}) {
        QTest::addRow("%d discrete steps", steps) << 0.0 << 100.0 << steps;
    }
}

// #170: from minimumSizeHint() up the labels stay inside and the first and last ones are drawn, also where one
// side only grows
void tst_IndustrialKnob::minimumSizeKeepsTheEnds()
{
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, discreteSteps);

    IndustrialKnob knob;
    knob.setRange(minimum, maximum);
    if (discreteSteps > 0) {
        knob.setMode(IndustrialKnob::KnobMode::Discrete);
        knob.setDiscreteSteps(discreteSteps);
    }
    const QSize hint = knob.minimumSizeHint();
    for (const QSize &extra : {QSize(0, 0), QSize(1, 0), QSize(0, 1), QSize(5, 5), QSize(20, 0), QSize(0, 20), QSize(20, 23),
                               QSize(40, 45), QSize(80, 90), QSize(200, 0), QSize(0, 200)}) {
        const QSize size = hint + extra;
        QVERIFY2(sizeKeepsTheEnds(knob, size.width(), size.height()),
                 qPrintable(QStringLiteral("%1 x %2, minimum %3 x %4").arg(size.width()).arg(size.height()).arg(hint.width()).arg(hint.height())));
    }
}

// #170: a font too wide for 80 x 90 raises minimumSizeHint() to the smallest size that keeps the labels, and no further
void tst_IndustrialKnob::minimumSizeHintMakesRoomForAWideFont()
{
    int checked = 0;
    for (double maximum : {1e6, 1e7, 1e9, 1e12}) {
        for (int stretch : {100, 150, 200, 250, 300, 400}) {
            IndustrialKnob knob;
            knob.setRange(0.0, maximum);
            knob.setValueDisplayVisible(false); // #226: the labels, not the readout, make the minimum here
            QFont wide = knob.font();
            wide.setStretch(stretch);
            knob.setFont(wide);

            const int hint = knob.minimumSizeHint().width();
            // Where the ends do not fit even at the ceiling only the first one is required
            if (hint <= 80 || hint >= 160 || !widthKeepsTheEnds(knob, 160)) {
                continue;
            }
            ++checked;
            QVERIFY2(widthKeepsTheEnds(knob, hint),
                     qPrintable(QStringLiteral("0-%1, stretch %2 at %3").arg(maximum).arg(stretch).arg(hint)));
            QVERIFY2(!widthKeepsTheEnds(knob, hint - 1),
                     qPrintable(QStringLiteral("0-%1, stretch %2: %3 is enough, the minimum is %4").arg(maximum).arg(stretch).arg(hint - 1).arg(hint)));
        }
    }
    QVERIFY2(checked > 0, "no font gives a size between the floor and the ceiling");
}

// #170: a label too wide for 80 x 90 raises minimumSizeHint() also where the ends are not the limit: on a full turn the
// only label drawn is the first one, at the top, and the dial cannot help
void tst_IndustrialKnob::minimumSizeHintMakesRoomForALabelAtTheTop()
{
    int checked = 0;
    for (int stretch : {100, 150, 200, 300}) {
        IndustrialKnob knob;
        knob.setRange(-9e18, 9e18);
        knob.setValueDisplayVisible(false); // #226: the labels, not the readout, make the minimum here
        knob.setStartAngle(0.0);
        knob.setSpanAngle(360.0);
        QFont wide = knob.font();
        wide.setStretch(stretch);
        knob.setFont(wide);

        const int hint = knob.minimumSizeHint().width();
        // #226: at the height of the minimum and at the height from which the dial no longer grows
        const auto inside = [&](int width) {
            const int lowest = (width * 9 + 7) / 8;
            const int tallest = std::max(lowest, static_cast<int>(std::ceil(width / internal::kKnobSideOfHeight)));
            const std::array<int, 2> heights{lowest, tallest};
            return std::all_of(heights.begin(), heights.end(), [&](int height) {
                return internal::knobLabelsInside(drawnInk(scaleLabelsAt(knob, drawnGeometryOf(knob, width, height))),
                                                  width, height);
            });
        };
        if (hint <= 80 || hint >= 160) {
            continue;
        }
        ++checked;
        QVERIFY2(inside(hint) && !inside(hint - 1), qPrintable(QStringLiteral("stretch %1 at %2").arg(stretch).arg(hint)));
    }
    QVERIFY2(checked > 0, "no stretched font gives a size between the floor and the ceiling");
}

void tst_IndustrialKnob::minimumSizeHintFollowsConfiguration_data()
{
    using Change = std::function<void(IndustrialKnob &)>;
    QTest::addColumn<Change>("prepare");
    QTest::addColumn<Change>("change");
    QTest::addColumn<bool>("hintChanges");
    QTest::addColumn<bool>("readoutDecides"); // The minimum before the change is decided by the readout (test hook)

    const Change nothing = [](IndustrialKnob &) {};
    const Change longRange = [](IndustrialKnob &k) { k.setRange(0.0, 1e12); };
    QTest::addRow("range") << nothing << Change([](IndustrialKnob &k) { k.setRange(0.0, 1e12); }) << true << false;
    QTest::addRow("maximum") << nothing << Change([](IndustrialKnob &k) { k.setMaximum(1e12); }) << true << false;
    QTest::addRow("precision") << Change([](IndustrialKnob &k) { k.setRange(0.0, 123456789.5); })
                               << Change([](IndustrialKnob &k) { k.setPrecision(1); }) << true << false;
    QTest::addRow("mode") << longRange << Change([](IndustrialKnob &k) { k.setMode(IndustrialKnob::KnobMode::Discrete); }) << true << false;
    QTest::addRow("span angle") << longRange << Change([](IndustrialKnob &k) { k.setSpanAngle(360.0); }) << true << false;
    QTest::addRow("start angle") << longRange << Change([](IndustrialKnob &k) { k.setStartAngle(-90.0); }) << false << false;
    QTest::addRow("major ticks") << longRange << Change([](IndustrialKnob &k) { k.setMajorTicks(4); }) << false << false;
    QTest::addRow("discrete steps") << Change([](IndustrialKnob &k) { k.setMode(IndustrialKnob::KnobMode::Discrete); })
                                    << Change([](IndustrialKnob &k) { k.setDiscreteSteps(100); }) << false << false;
    // #226: the readout is part of the minimum
    QTest::addRow("unit") << nothing << Change([](IndustrialKnob &k) { k.setUnit(QStringLiteral("kilopascal")); }) << true << false;
    // The first configuration whose minimum the readout decides (it does not fit the pod one pixel narrower), found
    // through the test hook: hiding the value display must change that minimum. The longest unit first, so that the
    // readout sets the minimum alone: with the integer metrics of Windows the readout of 0-8000 RPM decides 91 px, and
    // the labels without the pod need 91 px too, so hiding the readout changes nothing there
    QTest::addRow("value display") << Change([](IndustrialKnob &k) {
        for (const char *unit : {"kilopascal abs", "kilopascal", "bar abs", "kPa", "RPM"}) {
            k.setRange(0.0, 8000.0);
            k.setUnit(QString::fromLatin1(unit));
            static_cast<void>(k.minimumSizeHint());
            if (internal::IndustrialKnobTestAccess::lastMinimumReadoutDecided(k)) return;
        }
    }) << Change([](IndustrialKnob &k) { k.setValueDisplayVisible(false); }) << true << true;
    QTest::addRow("font") << longRange << Change([](IndustrialKnob &k) {
        QFont wide = k.font();
        wide.setStretch(200);
        k.setFont(wide);
    }) << false << false; // Without fonts no property of the font changes the metrics at a pixel size
}

// #170: minimumSizeHint() is that of a new knob with the same configuration after every setter it depends on, and the
// layout that holds the knob sees it without being invalidated by hand (updateGeometry())
void tst_IndustrialKnob::minimumSizeHintFollowsConfiguration()
{
    using Change = std::function<void(IndustrialKnob &)>;
    QFETCH(Change, prepare);
    QFETCH(Change, change);
    QFETCH(bool, hintChanges);
    QFETCH(bool, readoutDecides);

    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *knob = new IndustrialKnob(&parent);
    prepare(*knob);
    layout->addWidget(knob);
    parent.show();
    QVERIFY(QTest::qWaitForWindowExposed(&parent));

    const int before = knob->minimumSizeHint().width();
    QVERIFY2(!readoutDecides || internal::IndustrialKnobTestAccess::lastMinimumReadoutDecided(*knob),
             "no configuration whose minimum the readout decides");
    QCOMPARE(layout->minimumSize().width(), before);

    // Also where the value stays the same: a setter that does not call updateGeometry() posts no request
    QCoreApplication::sendPostedEvents(&parent, QEvent::LayoutRequest);
    LayoutRequests requests;
    parent.installEventFilter(&requests);
    change(*knob);
    QCoreApplication::sendPostedEvents(&parent, QEvent::LayoutRequest);
    parent.removeEventFilter(&requests);
    QVERIFY(requests.count > 0);
    const int after = knob->minimumSizeHint().width();

    IndustrialKnob fresh;
    prepare(fresh);
    change(fresh);
    QCOMPARE(after, fresh.minimumSizeHint().width());
    if (hintChanges) {
        QVERIFY2(after != before, qPrintable(QStringLiteral("still %1").arg(after)));
    }
    QCOMPARE(layout->minimumSize().width(), after);
}

// #184: configurations for the checks of the text-metrics table of minimumSizeHint(): ranges, precisions, the
// discrete mode, and fonts that differ from the application font in more than family, weight and style, at the
// same pixel size
static void addMinimumTableRows()
{
    using Setup = std::function<void(IndustrialKnob &)>;
    QTest::addColumn<Setup>("setup");
    const QFont app = QApplication::font();
    QTest::addRow("default") << Setup([](IndustrialKnob &) {});
    QTest::addRow("0 to 1e12, precision 3, 20 ticks") << Setup([](IndustrialKnob &k) {
        k.setRange(0.0, 1e12);
        k.setPrecision(3);
        k.setMajorTicks(20);
    });
    QTest::addRow("-1e12 to 1e12, precision 0") << Setup([](IndustrialKnob &k) {
        k.setRange(-1e12, 1e12);
        k.setPrecision(0);
    });
    // Above the floor of 80 px in all 8 configurations, also with letter spacing (minimumTableNotKeptAcrossComputations)
    QTest::addRow("-1e6 to 1e6, precision 0, letter spacing") << Setup([app](IndustrialKnob &k) {
        k.setRange(-1e6, 1e6);
        k.setPrecision(0);
        k.setFont(TextMetricsTest::spacedFont(app));
    });
    QTest::addRow("discrete, 12 steps") << Setup([](IndustrialKnob &k) {
        k.setMode(IndustrialKnob::KnobMode::Discrete);
        k.setDiscreteSteps(12);
    });
    QTest::addRow("letter spacing") << Setup([app](IndustrialKnob &k) { k.setFont(TextMetricsTest::spacedFont(app)); });
    QTest::addRow("stretch") << Setup([app](IndustrialKnob &k) {
        QFont f = app;
        f.setStretch(QFont::ExtraExpanded);
        k.setFont(f);
    });
    QTest::addRow("capitals") << Setup([app](IndustrialKnob &k) {
        QFont f = app;
        f.setCapitalization(QFont::AllUppercase);
        k.setFont(f);
    });
    QTest::addRow("no kerning") << Setup([app](IndustrialKnob &k) {
        QFont f = app;
        f.setKerning(false);
        k.setFont(f);
    });
    QTest::addRow("other family, italic") << Setup([app](IndustrialKnob &k) { k.setFont(FontTest::otherFont(app)); });
    QTest::addRow("doubled font") << Setup([](IndustrialKnob &k) { k.setFont(FontTest::doubledFont()); });
}

void tst_IndustrialKnob::minimumWithTableEqualsReference_data()
{
    addMinimumTableRows();
}

// #184: minimumSizeHint() with its table (each label measured once in the width and radius searches) is the same
// as the reference that measures every label at every size tried, as before the table
void tst_IndustrialKnob::minimumWithTableEqualsReference()
{
    using Setup = std::function<void(IndustrialKnob &)>;
    using Access = internal::IndustrialKnobTestAccess;
    QFETCH(Setup, setup);
    IndustrialKnob withTable;
    setup(withTable);
    IndustrialKnob reference;
    setup(reference);
    Access::setMinimumWithoutTable(reference, true);
    QCOMPARE(withTable.minimumSizeHint(), reference.minimumSizeHint());
    // The table was used, and the reference did not use it
    QVERIFY(!Access::lastMinimumMeasures(withTable).empty());
    QVERIFY(Access::lastMinimumMeasures(reference).empty());
}

void tst_IndustrialKnob::minimumMeasuresEachTextOnce_data()
{
    addMinimumTableRows();
}

// #184: one computation of minimumSizeHint() measures each label at each font size once
void tst_IndustrialKnob::minimumMeasuresEachTextOnce()
{
    using Setup = std::function<void(IndustrialKnob &)>;
    QFETCH(Setup, setup);
    IndustrialKnob knob;
    setup(knob);
    (void)knob.minimumSizeHint();
    const auto log = internal::IndustrialKnobTestAccess::lastMinimumMeasures(knob);
    QVERIFY(!log.empty());
    const QString repeated = TextMetricsTest::repeatedMeasure(log);
    QVERIFY2(repeated.isEmpty(), qPrintable(repeated));
}

void tst_IndustrialKnob::minimumFormatsEachLabelOnce_data()
{
    addMinimumTableRows();
}

// #184: one computation of minimumSizeHint() formats each label text once, not at every width and radius tried
void tst_IndustrialKnob::minimumFormatsEachLabelOnce()
{
    using Setup = std::function<void(IndustrialKnob &)>;
    using Access = internal::IndustrialKnobTestAccess;
    QFETCH(Setup, setup);
    IndustrialKnob knob;
    setup(knob);
    (void)knob.minimumSizeHint();
    const int ticks = knob.mode() == IndustrialKnob::KnobMode::Discrete ? std::max(1, knob.discreteSteps() - 1)
                                                                          : std::max(1, knob.majorTicks());
    QCOMPARE(Access::lastMinimumLabelFormats(knob), static_cast<quint64>(ticks) + 1);
    // The search laid out sizes from the table
    QVERIFY(!Access::lastMinimumMeasures(knob).empty());
}

// #184: the table lives for one computation. After a font change at the same pixel sizes, minimumSizeHint() is
// that of the reference with the new font, not one measured with the labels of the old font. The change is one of
// letter spacing: a change of family (the test font of tests/fonts) leaves the minimum of this knob at the floor
// at QT_SCALE_FACTOR 2 and without installed fonts, where it would check nothing
void tst_IndustrialKnob::minimumTableNotKeptAcrossComputations()
{
    // Labels that decide the size: the default knob stops at the floor of 80 px, which no font change moves
    const auto configure = [](IndustrialKnob &k) {
        k.setRange(-1e6, 1e6);
        k.setPrecision(0);
    };
    IndustrialKnob knob;
    configure(knob);
    const QSize first = knob.minimumSizeHint();
    const QFont other = TextMetricsTest::spacedFont(QApplication::font());
    knob.setFont(other);
    const QSize second = knob.minimumSizeHint();
    IndustrialKnob reference;
    configure(reference);
    reference.setFont(other);
    internal::IndustrialKnobTestAccess::setMinimumWithoutTable(reference, true);
    const QSize expected = reference.minimumSizeHint();
    QVERIFY2(expected != first, qPrintable(QStringLiteral("the font change leaves the minimum at %1: it checks nothing")
                                               .arg(first.width())));
    QCOMPARE(second, expected);
}

void tst_IndustrialKnob::dialFollowsTheDrawnLabels_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("height");
    QTest::addColumn<double>("maximum");
    QTest::addRow("160x180, 0-10000000") << 160 << 180 << 10000000.0;
    QTest::addRow("220x240, 0-10000000") << 220 << 240 << 10000000.0;
    QTest::addRow("300x330, 0-10000000") << 300 << 330 << 10000000.0;
    QTest::addRow("160x180, 0-1000000") << 160 << 180 << 1000000.0;
    QTest::addRow("300x330, 0-100000") << 300 << 330 << 100000.0;
}

// #170: the dial is drawn at the largest radius at which the labels selected at that radius, and not the ones left
// out, stay inside. Taken from the pixels of the scale: the ticks end 0.8 px past the scale radius (round cap of the
// 1.6 px pen), and 1.5 px covers the rounding to a pixel and of the centre measured, as in the clicks above
void tst_IndustrialKnob::dialFollowsTheDrawnLabels()
{
    QFETCH(int, width);
    QFETCH(int, height);
    QFETCH(double, maximum);

    IndustrialKnob knob;
    knob.setRange(0.0, maximum);
    knob.resize(width, height);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));

    const internal::KnobScaleGeometry expected = drawnGeometryOf(knob, width, height);
    QVERIFY(expected.radius < internal::knobScaleGeometry(width, height).radius);
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY2(std::abs(dial.radius - (expected.scaleRadius + 0.8)) <= 1.5,
             qPrintable(QStringLiteral("scale drawn at %1, expected %2 + 0.8").arg(dial.radius).arg(expected.scaleRadius)));
    // The grip is drawn on every paint, not with the static scale: 0.65 of the radius, plus half of its 1.2 px pen
    QVERIFY2(std::abs(dial.grip - (expected.radius * 0.65 + 0.6)) <= 1.0,
             qPrintable(QStringLiteral("grip drawn at %1, expected %2 + 0.6").arg(dial.grip).arg(expected.radius * 0.65)));
}

// #170: the labels and the radius depend on the precision, so the static scale has to follow it. On a knob that is
// shown: grab() sends a hidden widget a resize event, which drops the cache anyway
void tst_IndustrialKnob::precisionChangesTheLabelsDrawn()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 1.0);
    knob.setValueDisplayVisible(false);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const QImage before = FontTest::render(knob);
    knob.setPrecision(2);

    IndustrialKnob fresh;
    fresh.setRange(0.0, 1.0);
    fresh.setValueDisplayVisible(false);
    fresh.setPrecision(2);
    fresh.resize(220, 240);
    fresh.show();
    QVERIFY(QTest::qWaitForWindowExposed(&fresh));
    QVERIFY(FontTest::render(fresh) != before);
    QCOMPARE(FontTest::render(knob), FontTest::render(fresh));
}

// #170: wherever a label falls on the dial, its pixels stay inside the ink measured once for its text and font size,
// on a pixmap as the static scale. Every pixel with any ink counts, with the rectangle centred on a device pixel
void tst_IndustrialKnob::labelInkStaysInsideItsMeasure()
{
    IndustrialKnob knob;
    const qreal dpr = knob.devicePixelRatioF();
    for (int pixelSize : {7, 8, 9, 10, 11}) {
        QFont font = knob.font();
        font.setPixelSize(pixelSize);
        font.setBold(true);
        const QFontMetricsF fm(font);
        for (const QString &text : {QStringLiteral("0"), QStringLiteral("12"), QStringLiteral("20"), QStringLiteral("100"), QStringLiteral("8000"),
                                    QStringLiteral("-1000"), QStringLiteral("100000")}) {
            const QRectF rect = fm.boundingRect(text);
            const internal::TextInkBox ink = internal::measureCenteredTextInk(text, font, rect.width(), rect.height(), dpr);
            for (int i = 0; i < 60; ++i) {
                const double x = std::round((60.0 + i * 1.37) * dpr) / dpr;
                const double y = std::round((40.0 + i * 0.83) * dpr) / dpr;
                QPixmap pixmap(QSize(220, 160) * dpr);
                pixmap.setDevicePixelRatio(dpr);
                pixmap.fill(Qt::transparent);
                {
                    QPainter painter(&pixmap);
                    painter.setRenderHint(QPainter::Antialiasing, true);
                    painter.setRenderHint(QPainter::TextAntialiasing, true);
                    painter.setFont(font);
                    painter.setPen(Qt::white);
                    painter.drawText(QRectF(x - rect.width() * 0.5, y - rect.height() * 0.5, rect.width(), rect.height()),
                                     Qt::AlignCenter | Qt::TextDontClip, text);
                }
                const QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
                QRect drawn;
                for (int py = 0; py < image.height(); ++py) {
                    const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(py));
                    for (int px = 0; px < image.width(); ++px) {
                        if (qAlpha(line[px]) != 0) {
                            drawn |= QRect(px, py, 1, 1);
                        }
                    }
                }
                const double slack = 1e-6;
                QVERIFY2(drawn.left() / dpr - x >= ink.left - slack && (drawn.right() + 1) / dpr - x <= ink.right + slack
                             && drawn.top() / dpr - y >= ink.top - slack && (drawn.bottom() + 1) / dpr - y <= ink.bottom + slack,
                         qPrintable(QStringLiteral("%1 at %2 px, centre %3, %4").arg(text).arg(pixelSize).arg(x).arg(y)));
            }
        }
    }
}

void tst_IndustrialKnob::dprChangeOfAVisibleKnob_data()
{
    QTest::addColumn<double>("target");
    for (double target : {1.25, 1.5, 2.0}) {
        QTest::addRow("to DPR %g", target) << target;
    }
}

// #170: a window moved to a monitor of another DPR is repainted. From that repaint the scale and the ink follow the new
// DPR, as in a new knob, and the layout that holds the knob gets the new minimum, once, without being told by hand.
// #226: the minimum after the change is that of a new knob at the new DPR, for every range; among the ranges, at least
// one whose minimum differs between the two DPRs, found by asking new knobs at both DPRs (FakeDprKnob), so that a knob
// that keeps the minimum of the old DPR fails here
void tst_IndustrialKnob::dprChangeOfAVisibleKnob()
{
    QFETCH(double, target);

    struct Range {
        double maximum;
        int precision;
    };
    std::vector<Range> ranges;
    for (double maximum : {1e7, 1e8, 1e9, 1e10, 1e11, 1e12}) {
        ranges.push_back({maximum, 0});
    }
    const auto minimumAt = [](double dpr, const Range &range) {
        FakeDprKnob knob;
        knob.fakeDpr = dpr;
        knob.setRange(0.0, range.maximum);
        knob.setPrecision(range.precision);
        return knob.minimumSizeHint();
    };
    const auto differsAtTarget = [&](const Range &range) { return minimumAt(1.0, range) != minimumAt(target, range); };
    if (std::none_of(ranges.begin(), ranges.end(), differsAtTarget)) {
        bool found = false;
        for (int precision : {0, 1, 2, 3}) {
            for (double maximum = 10.0; maximum <= 1e12 && !found; maximum *= 10.0) {
                for (double m : {maximum, maximum * 2.5, maximum * 8.0}) {
                    if (!found && differsAtTarget({m, precision})) {
                        ranges.push_back({m, precision});
                        found = true;
                    }
                }
            }
        }
    }
    QVERIFY2(std::any_of(ranges.begin(), ranges.end(), differsAtTarget),
             "no range whose minimum differs between DPR 1 and the target");

    int differs = 0;
    for (const Range &range : ranges) {
        const double maximum = range.maximum;
        QWidget parent;
        auto *layout = new QVBoxLayout(&parent);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *knob = new FakeDprKnob(&parent);
        knob->setFocusPolicy(Qt::NoFocus); // The last window shown takes the focus, and its knob draws the focus ring
        knob->setRange(0.0, maximum);
        knob->setPrecision(range.precision);
        layout->addWidget(knob);
        parent.resize(200, 220);
        parent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&parent));

        const QSize before = knob->minimumSizeHint();
        QCOMPARE(layout->minimumSize().width(), before.width());
        knob->repaint();
        QCoreApplication::sendPostedEvents(&parent, QEvent::LayoutRequest);

        LayoutRequests requests;
        parent.installEventFilter(&requests);
        knob->fakeDpr = target;
        QCOMPARE(knob->devicePixelRatioF(), target);
        knob->repaint();
        QCoreApplication::sendPostedEvents(&parent, QEvent::LayoutRequest);
        QVERIFY2(requests.count > 0, qPrintable(QStringLiteral("0-%1: no layout request").arg(maximum)));

        // The same parent and size, at the new DPR from the start
        QWidget freshParent;
        auto *freshLayout = new QVBoxLayout(&freshParent);
        freshLayout->setContentsMargins(0, 0, 0, 0);
        auto *fresh = new FakeDprKnob(&freshParent);
        fresh->fakeDpr = target;
        fresh->setFocusPolicy(Qt::NoFocus);
        fresh->setRange(0.0, maximum);
        fresh->setPrecision(range.precision);
        freshLayout->addWidget(fresh);
        freshParent.resize(parent.size());
        freshParent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&freshParent));
        QCOMPARE(fresh->size(), knob->size());

        QCOMPARE(knob->minimumSizeHint(), fresh->minimumSizeHint());
        QCOMPARE(layout->minimumSize().width(), fresh->minimumSizeHint().width());
        differs += fresh->minimumSizeHint() != before ? 1 : 0;
        const QImage drawn = FontTest::render(*knob);
        const QImage expected = FontTest::render(*fresh);
        QVERIFY2(FontTest::differingPixelCount(drawn, expected) == 0,
                 qPrintable(QStringLiteral("0-%1: %2 pixels differ, %3 x %4 and %5 x %6")
                                .arg(maximum).arg(FontTest::differingPixelCount(drawn, expected))
                                .arg(drawn.width()).arg(drawn.height()).arg(expected.width()).arg(expected.height())));

        // Once: the next repaints at this DPR do not disturb the layout
        requests.count = 0;
        knob->repaint();
        knob->repaint();
        QCoreApplication::sendPostedEvents(&parent, QEvent::LayoutRequest);
        QCOMPARE(requests.count, 0);
        parent.removeEventFilter(&requests);
    }
    QVERIFY2(differs > 0, "the minimum is the same at both DPRs for every range");

    // Asked for before the repaint, or on a knob that is not shown: the minimum of the DPR of that moment, on the same
    // ranges (one of them with a minimum that differs between the two DPRs)
    for (const Range &range : ranges) {
        FakeDprKnob knob;
        knob.setRange(0.0, range.maximum);
        knob.setPrecision(range.precision);
        QVERIFY(!knob.minimumSizeHint().isEmpty());
        knob.fakeDpr = target;
        FakeDprKnob fresh;
        fresh.fakeDpr = target;
        fresh.setRange(0.0, range.maximum);
        fresh.setPrecision(range.precision);
        QCOMPARE(knob.minimumSizeHint(), fresh.minimumSizeHint());
    }
}

// #177: the ink of the labels is measured on a raster when the scale is built, and kept. A repaint, a colour or a value
// measures nothing; a new font or a new DPR measures the labels again
void tst_IndustrialKnob::repaintDoesNotMeasureTheLabelsAgain()
{
    using Access = internal::IndustrialKnobTestAccess;
    FakeDprKnob knob;
    knob.setFocusPolicy(Qt::NoFocus);
    knob.setRange(0.0, 8000.0);
    knob.resize(160, 180);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    knob.repaint();
    const quint64 shown = Access::labelInkMeasureCount(knob);
    QVERIFY2(shown > 0, "no label measured on the first paint");

    for (int i = 0; i < 100; ++i) {
        knob.repaint();
    }
    QCOMPARE(Access::labelInkMeasureCount(knob), shown);

    const QColor colours[] = {Qt::red, Qt::green, Qt::blue};
    for (const QColor &colour : colours) {
        knob.setKnobColor(colour);
        knob.setPointerColor(colour);
        knob.setScaleColor(colour);
        knob.setTrackColor(colour);
        knob.setTextColor(colour);
        knob.repaint();
    }
    for (int i = 0; i <= 80; ++i) {
        knob.setValue(i * 100.0);
        knob.repaint();
    }
    QCOMPARE(Access::labelInkMeasureCount(knob), shown);

    knob.setFont(FontTest::otherFont(knob.font()));
    knob.repaint();
    const quint64 afterFont = Access::labelInkMeasureCount(knob);
    QVERIFY2(afterFont > shown, "a new font did not measure the labels");
    knob.repaint();
    QCOMPARE(Access::labelInkMeasureCount(knob), afterFont);

    knob.fakeDpr = knob.devicePixelRatioF() == 2.0 ? 1.5 : 2.0;
    knob.repaint();
    const quint64 afterDpr = Access::labelInkMeasureCount(knob);
    QVERIFY2(afterDpr > afterFont, "a new DPR did not measure the labels");
    knob.repaint();
    QCOMPARE(Access::labelInkMeasureCount(knob), afterDpr);
}

void tst_IndustrialKnob::dragGoesToTheStep_data()
{
    QTest::addColumn<double>("maximum");
    QTest::addColumn<double>("step");
    QTest::addColumn<int>("precision");
    QTest::addColumn<double>("limitLow"); // NaN: no limits
    QTest::addColumn<double>("limitHigh");
    QTest::addColumn<int>("discreteSteps"); // 0: Continuous
    QTest::addColumn<double>("start");
    QTest::addColumn<double>("via"); // NaN: one move; otherwise a first move there
    QTest::addColumn<double>("proposed"); // Where the pointer asks the value to go, without rounding
    QTest::addColumn<double>("expected");
    const double none = std::numeric_limits<double>::quiet_NaN();
    struct Row {
        const char *name;
        double maximum, step;
        int precision;
        double limitLow, limitHigh;
        int discreteSteps;
        double start, proposed, expected;
        double via = std::numeric_limits<double>::quiet_NaN();
    };
    // The pointer is measured on the pixels of the dial, to about 0.4 of a unit of 0-100 at 220 x 240: every proposed
    // value is at least 1 unit away from a midpoint between two candidates
    const Row rows[] = {
        // The measurement of #244: 63.83 with step 1 and precision 0
        {"0-100 step 1, 63.95", 100.0, 1.0, 0, none, none, 0, 50.0, 63.95, 64.0},
        {"0-100 step 10, 57.4", 100.0, 10.0, 0, none, none, 0, 50.0, 57.4, 60.0},
        {"0-100 step 10, 53: stays on 50", 100.0, 10.0, 0, none, none, 0, 50.0, 53.0, 50.0},
        // An end off the grid: a value of its own
        {"0-100 step 30, 93", 100.0, 30.0, 0, none, none, 0, 60.0, 93.0, 90.0},
        {"0-100 step 30, 94, the grid point nearer", 100.0, 30.0, 0, none, none, 0, 60.0, 94.0, 90.0},
        {"0-100 step 30, 97, the end nearer", 100.0, 30.0, 0, none, none, 0, 60.0, 97.0, 100.0},
        // Limits off the grid: the same
        {"limits 25-75 step 10, past the high limit", 100.0, 10.0, 0, 25.0, 75.0, 0, 50.0, 85.0, 75.0},
        {"limits 25-75 step 10, 73.5, the limit nearer", 100.0, 10.0, 0, 25.0, 75.0, 0, 50.0, 73.5, 75.0},
        {"limits 25-75 step 10, 26.5, the limit nearer", 100.0, 10.0, 0, 25.0, 75.0, 0, 50.0, 26.5, 25.0},
        {"limits 25-75 step 10, 28.5", 100.0, 10.0, 0, 25.0, 75.0, 0, 50.0, 28.5, 30.0},
        // A step finer than the precision: the step only
        {"step 2.5, precision 0", 100.0, 2.5, 0, none, none, 0, 50.0, 61.8, 62.5},
        // A start off the grid: the value stays until the nearest grid point is on the side the pointer moved to
        {"from 53, up 1: stays", 100.0, 10.0, 0, none, none, 0, 53.0, 54.0, 53.0},
        {"from 53, up 3", 100.0, 10.0, 0, none, none, 0, 53.0, 56.0, 60.0},
        {"from 53, down 1", 100.0, 10.0, 0, none, none, 0, 53.0, 52.0, 50.0},
        {"from 57, down 1.5: stays", 100.0, 10.0, 0, none, none, 0, 57.0, 55.5, 57.0},
        {"from 57, down 3", 100.0, 10.0, 0, none, none, 0, 57.0, 54.0, 50.0},
        {"from 57, up 2", 100.0, 10.0, 0, none, none, 0, 57.0, 59.0, 60.0},
        // The side is the one from the start of the drag: back near the start, the value is the start again
        {"from 53, up to 60, back up 1", 100.0, 10.0, 0, none, none, 0, 53.0, 54.0, 53.0, 56.0},
        {"from 57, down to 50, back down 1.5", 100.0, 10.0, 0, none, none, 0, 57.0, 55.5, 57.0, 54.0},
        // Discrete mode: its positions (0, 25, 50, 75, 100), not the step
        {"Discrete 5, step 10, 60", 100.0, 10.0, 0, none, none, 5, 50.0, 60.0, 50.0},
        {"Discrete 5, step 10, 66", 100.0, 10.0, 0, none, none, 5, 50.0, 66.0, 75.0},
        // A step coarser than the positions: still the positions
        {"Discrete 5, step 30, 72", 100.0, 30.0, 0, none, none, 5, 50.0, 72.0, 75.0},
    };
    for (const Row &r : rows) {
        QTest::addRow("%s", r.name) << r.maximum << r.step << r.precision << r.limitLow << r.limitHigh << r.discreteSteps
                                    << r.start << r.via << r.proposed << r.expected;
    }
}

// #244: in Continuous mode a drag takes the value to the nearest of the grid points minimum + k·step inside the
// interval allowed and the two ends of that interval (the ends of the scale, or the limits), so that what is committed
// is on the step as with the keys. From a value off the grid, it stays until the nearest grid point lies on the side
// the pointer moved to. Discrete mode keeps its positions
void tst_IndustrialKnob::dragGoesToTheStep()
{
    QFETCH(double, maximum);
    QFETCH(double, step);
    QFETCH(int, precision);
    QFETCH(double, limitLow);
    QFETCH(double, limitHigh);
    QFETCH(int, discreteSteps);
    QFETCH(double, start);
    QFETCH(double, via);
    QFETCH(double, proposed);
    QFETCH(double, expected);

    IndustrialKnob knob;
    knob.setRange(0.0, maximum);
    knob.setStep(step);
    knob.setPrecision(precision);
    if (discreteSteps > 0) {
        knob.setMode(IndustrialKnob::KnobMode::Discrete);
        knob.setDiscreteSteps(discreteSteps);
    }
    if (!std::isnan(limitLow)) {
        knob.setValueLimits(limitLow, limitHigh);
    }
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);
    knob.setValue(start);
    QCOMPARE(knob.value(), start);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
    const double press = -90.0; // Away from the angle of the value: the drag is relative
    const double to = press + (proposed - start) / maximum * knob.spanAngle();
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, press));
    if (!std::isnan(via)) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, press + (via - start) / maximum * knob.spanAngle()));
        QVERIFY(knob.value() != start);
    }
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, (press + to) * 0.5));
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, to));
    const double v = knob.value();
    QVERIFY2(std::abs(v - expected) < 1e-9, qPrintable(QStringLiteral("value %1, expected %2").arg(v, 0, 'g', 17).arg(expected)));
    if (discreteSteps == 0) {
        // On the grid exactly, unless it is an end, a limit or the start off the grid
        const double k = std::round(v / step);
        const bool atAnEnd = v == 0.0 || v == maximum || v == limitLow || v == limitHigh || v == start;
        QVERIFY2(atAnEnd || v == k * step,
                 qPrintable(QStringLiteral("value %1 is not minimum + %2 x step").arg(v, 0, 'g', 17).arg(k)));
    }
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, to));
    QCOMPARE(knob.value(), v);
    QCOMPARE(committed.count(), v == start ? 0 : 1);
}

void tst_IndustrialKnob::scaleLabelsFollowThePrecision_data()
{
    ScaleLabelCases::addRows();
}

// #208: the scale labels have the decimals of the precision, as few as write every tick exactly, more only to keep
// adjacent labels distinct: the texts minimumSizeHint() measures as label boxes, those the static scale draws
void tst_IndustrialKnob::scaleLabelsFollowThePrecision()
{
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, majorTicks);
    QFETCH(int, precision);
    QFETCH(QStringList, expected);
    IndustrialKnob w;
    w.setRange(minimum, maximum);
    w.setMajorTicks(majorTicks);
    w.setPrecision(precision);
    (void)w.minimumSizeHint();
    std::set<QString> measured;
    for (const auto &m : internal::IndustrialKnobTestAccess::lastMinimumMeasures(w)) {
        if (m.kind == internal::TextMetricsTable::Kind::BoundingRect) measured.insert(m.text);
    }
    const std::set<QString> labels(expected.cbegin(), expected.cend());
    QCOMPARE(QStringList(measured.cbegin(), measured.cend()), QStringList(labels.cbegin(), labels.cend()));
}

// #226 (a): from minimumSizeHint() up, at any proportions, the ink of every label drawn keeps out of the pod, its border
// and the rasterization margin beyond it. On the layout, so also where the glyphs are boxes
void tst_IndustrialKnob::labelsKeepOutOfThePodOnTheLayout_data() { addMinimumRows(); }

void tst_IndustrialKnob::labelsKeepOutOfThePodOnTheLayout()
{
    QFETCH(int, caseIndex);
    QFETCH(QString, fontName);
    QFETCH(QSize, extra);
    IndustrialKnob knob;
    QString error;
    QVERIFY2(setUpMinimumRow(knob, caseIndex, fontName, extra, &error), qPrintable(error));
    const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
    QVERIFY(layout.podVisible);
    const QRectF keepOut = podKeepOut(layout.pod);
    for (int i : layout.drawn) {
        const internal::LayoutRect &ink = layout.ink[static_cast<size_t>(i)];
        const QRectF r(ink.x, ink.y, ink.w, ink.h);
        QVERIFY2(!r.intersects(keepOut),
                 qPrintable(QStringLiteral("%1x%2: label \"%3\" ink %4, pod with border and margin %5")
                                .arg(knob.width()).arg(knob.height()).arg(layout.texts[static_cast<size_t>(i)],
                                                                         describeRect(r), describeRect(keepOut))));
    }
}

// #226 (c): from minimumSizeHint() up, the box of every label drawn is at least kTickGap from the circle where the ticks
// end, in every direction: the label has its own radius, from the radial extent of its box. On the layout
void tst_IndustrialKnob::labelsKeepAGapFromTheTicksOnTheLayout_data() { addMinimumRows(); }

void tst_IndustrialKnob::labelsKeepAGapFromTheTicksOnTheLayout()
{
    QFETCH(int, caseIndex);
    QFETCH(QString, fontName);
    QFETCH(QSize, extra);
    IndustrialKnob knob;
    QString error;
    QVERIFY2(setUpMinimumRow(knob, caseIndex, fontName, extra, &error), qPrintable(error));
    const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
    const QPointF centre(layout.geometry.centerX, layout.geometry.centerY);
    QVERIFY(!layout.drawn.empty());
    for (int i : layout.drawn) {
        const internal::LayoutRect &box = layout.boxes[static_cast<size_t>(i)];
        const double gap = distanceToRect(centre, QRectF(box.x, box.y, box.w, box.h)) - layout.geometry.scaleRadius;
        QVERIFY2(gap >= kTickGap - 1e-9,
                 qPrintable(QStringLiteral("%1x%2: label \"%3\" at %4°: %5 px from the end of the ticks")
                                .arg(knob.width()).arg(knob.height()).arg(layout.texts[static_cast<size_t>(i)])
                                .arg(layout.angles[static_cast<size_t>(i)]).arg(gap, 0, 'f', 2)));
    }
}

// #226 (a), (c), rule A of the maintainer: the distances of the labels are laid out on the metrics of Qt (the tests
// above, through the hook), and the ink may enter them: the glyphs leave the box of the metrics by up to about 1.7
// logical px (docs/widgets.md). On the pixels, the ink of every label drawn leaves at least one device pixel clear of
// the pod (its rectangle with the border), of the drawn end of the ticks (the scale radius and the round cap of their
// pen), of the edge of the widget and of the ink of every other label. The ink: the pixels that differ between two
// renders that differ only in textColor, each given to the label whose box of the metrics is nearest
void tst_IndustrialKnob::labelPixelsKeepADevicePixelClear_data() { addMinimumRows(); }

void tst_IndustrialKnob::labelPixelsKeepADevicePixelClear()
{
    QFETCH(int, caseIndex);
    QFETCH(QString, fontName);
    QFETCH(QSize, extra);
    if (fontName == QLatin1String("test font") && metricsWithoutLetterSpacing()) QIW_SKIP(kQt62LetterSpacingSkip);
    IndustrialKnob knob;
    QString error;
    QVERIFY2(setUpMinimumRow(knob, caseIndex, fontName, extra, &error), qPrintable(error));
    const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
    // The letter-spaced font drawn as boxes: their metrics leave the spacing out (as Qt 6.2), so the boxes are measured
    // narrower than they are drawn. The layout is checked by labelsKeepOutOfThePodOnTheLayout and
    // labelsKeepAGapFromTheTicksOnTheLayout
    if (fontName == QLatin1String("test font")
        && !glyphsInFont(knob.font(), QStringList(layout.texts.begin(), layout.texts.end()))) {
        QIW_SKIP(kNoGlyphsSkip);
    }
    const QString pixelError = labelPixelsClearOf(knob, layout);
    QVERIFY2(pixelError.isEmpty(), qPrintable(pixelError));
}

// #226 (b): from minimumSizeHint() up the readout font is the largest pixel size from 11 px down to 7 pt at which the
// widest readout fits the pod with the rasterization margin, and the pod has the approved width. #64: 11 px times the
// ratio of the widget font to the application font, and the pod as high as expectedPodHeight(), higher than 22 px only
// where the labels keep out of it (reference::podAt())
void tst_IndustrialKnob::readoutFitsThePodOnTheLayout_data() { addMinimumRows(); }

void tst_IndustrialKnob::readoutFitsThePodOnTheLayout()
{
    QFETCH(int, caseIndex);
    QFETCH(QString, fontName);
    QFETCH(QSize, extra);
    IndustrialKnob knob;
    QString error;
    QVERIFY2(setUpMinimumRow(knob, caseIndex, fontName, extra, &error), qPrintable(error));
    const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
    const QString where = QStringLiteral("%1x%2: ").arg(knob.width()).arg(knob.height());
    QVERIFY2(std::abs(layout.pod.width() - expectedPodWidth(knob, knob.width())) < 1e-9,
             qPrintable(where + QStringLiteral("pod %1 px wide, expected %2")
                                    .arg(layout.pod.width()).arg(expectedPodWidth(knob, knob.width()))));
    const int pixelSize7pt = internal::minimumReadoutPixelSize(knob.logicalDpiY());
    const int largest = largestReadoutPixelSize(knob); // #64: 11 px times the font ratio
    const int size = layout.readoutPixelSize;
    QVERIFY2(size >= pixelSize7pt && size <= largest,
             qPrintable(where + QStringLiteral("readout at %1 px, outside %2-%3 px").arg(size).arg(pixelSize7pt).arg(largest)));
    QVERIFY2(readoutFitsAt(knob, size, layout.pod.width()),
             qPrintable(where + QStringLiteral("the widest readout at %1 px (%2 x %3) does not fit the pod (%4 x %5) with "
                                               "the margin")
                                    .arg(size).arg(widestReadoutInk(knob, size).width()).arg(widestReadoutInk(knob, size).height())
                                    .arg(layout.pod.width()).arg(layout.pod.height())));
    // #64: the size of the reference, which goes down where a pod higher than 22 px would cover the labels
    const int expected = reference::podAt(knob, knob.width(), knob.height()).pixelSize;
    QVERIFY2(size == expected,
             qPrintable(where + QStringLiteral("readout at %1 px, expected %2 px (largest %3 px)").arg(size).arg(expected).arg(largest)));
    // #64: the pod as high as the readout needs
    QVERIFY2(layout.pod.height() == expectedPodHeight(knob, size),
             qPrintable(where + QStringLiteral("pod %1 px high for a readout at %2 px, expected %3")
                                    .arg(layout.pod.height()).arg(size).arg(expectedPodHeight(knob, size))));
}

// #226 (b): from minimumSizeHint() up the readout, at both ends of the range, is drawn inside the pod border and
// centred in it, with and without fonts. The readout pixels from two renders that differ only in pointerColor, near
// the pod (the pointer is far from it)
void tst_IndustrialKnob::readoutPixelsInsideThePod_data() { addMinimumRows(); }

void tst_IndustrialKnob::readoutPixelsInsideThePod()
{
    QFETCH(int, caseIndex);
    QFETCH(QString, fontName);
    QFETCH(QSize, extra);
    if (fontName == QLatin1String("test font") && metricsWithoutLetterSpacing()) QIW_SKIP(kQt62LetterSpacingSkip);
    IndustrialKnob knob;
    QString error;
    QVERIFY2(setUpMinimumRow(knob, caseIndex, fontName, extra, &error), qPrintable(error));
    const double dpr = knob.devicePixelRatioF();
    // Drawn as boxes, the readout is checked inside the pod border, not centred: the antialiased edges of the boxes
    // leave margins that differ by 3 device px at a fractional DPR. Its layout is checked by readoutFitsThePodOnTheLayout
    const bool glyphs = glyphsInFont(knob.font(), widestReadoutCandidates(knob));
    for (const double value : {knob.minimum(), knob.maximum()}) {
        knob.setValue(value);
        const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
        const QRectF near = layout.pod.adjusted(-4.0, -4.0, 4.0, 4.0);
        const QRectF inner = podInterior(layout.pod);
        const QRectF innerDevice(inner.topLeft() * dpr, inner.bottomRight() * dpr);
        QRect ink;
        int outside = 0;
        for (const QPoint &p : pixelsOf(knob, [](IndustrialKnob &k, const QColor &c) { k.setPointerColor(c); })) {
            if (!near.contains(QPointF(p.x() + 0.5, p.y() + 0.5) / dpr)) continue;
            ink |= QRect(p, QSize(1, 1));
            const bool inside = p.x() >= innerDevice.left() - 1e-9 && p.x() + 1 <= innerDevice.right() + 1e-9
                                && p.y() >= innerDevice.top() - 1e-9 && p.y() + 1 <= innerDevice.bottom() + 1e-9;
            outside += inside ? 0 : 1;
        }
        const QString where = QStringLiteral("%1x%2, value %3: ").arg(knob.width()).arg(knob.height()).arg(value);
        QVERIFY2(!ink.isEmpty(), qPrintable(where + QStringLiteral("no readout ink")));
        // #64: with Qt 6.2 only, a readout out of the border whose ink is wider than the widest readout measured by
        // tightBoundingRect(), the measure the knob fits it on: the limitation of Qt 6.2 above. With Qt 6.3 and later
        // the check always applies
        if (outside != 0 && glyphs && metricsWithoutLetterSpacing()) {
            const QFontMetricsF fm(readoutFontOf(knob, layout.readoutPixelSize));
            double measured = 0.0;
            for (const QString &text : widestReadoutCandidates(knob)) {
                measured = std::max(measured, fm.tightBoundingRect(text).width());
            }
            if (measured < ink.width() / dpr) QIW_SKIP(kQt62TightBoundsSkip);
        }
        QVERIFY2(outside == 0,
                 qPrintable(where + QStringLiteral("%1 readout pixels outside the pod border: ink x %2-%3, y %4-%5 device "
                                                   "px, inside of the border x %6-%7, y %8-%9")
                                        .arg(outside).arg(ink.left()).arg(ink.right() + 1).arg(ink.top()).arg(ink.bottom() + 1)
                                        .arg(innerDevice.left(), 0, 'f', 1).arg(innerDevice.right(), 0, 'f', 1)
                                        .arg(innerDevice.top(), 0, 'f', 1).arg(innerDevice.bottom(), 0, 'f', 1)));
        // Centred as the Compass readout (approved by the maintainer, #226): the margins to the left and right differ
        // by 2 device px at most. On Windows at a fractional DPR 3, for any font: there the text drawn on the widget,
        // with full hinting, lands 1 device px to the right of the same text drawn on the image the knob measures its
        // ink on (measured in the CI probe of #226, run 46720561931: 1 device px at DPR 1.25 and 1.5, none at 1 and 2,
        // with the application font and the test font alike)
#ifdef Q_OS_WIN
        const double maxMarginDifference = dpr != std::round(dpr) ? 3.0 : 2.0;
#else
        const double maxMarginDifference = 2.0;
#endif
        const double left = ink.left() - innerDevice.left();
        const double right = innerDevice.right() - (ink.right() + 1);
        QVERIFY2(!glyphs || std::abs(left - right) <= maxMarginDifference + 1e-9,
                 qPrintable(where + QStringLiteral("readout margins %1 (left) and %2 (right) device px")
                                        .arg(left, 0, 'f', 2).arg(right, 0, 'f', 2)));
    }
    if (!glyphs) QIW_SKIP(kNoGlyphsSkip);
}

// #226 (b): where the readout decides the minimum (the test hook says so: one pixel narrower it does not fit the pod),
// the minimum is the smallest width at which its widest text fits at 7 pt, and no more, by the formulas of this test.
// Where the labels decide, the minimum is checked by searchEqualsTheReference; the default configuration stays at
// at the minimum of minimumSizeHintLimits
void tst_IndustrialKnob::minimumIsTheSmallestSizeTheReadoutFits()
{
    int checked = 0;
    for (const MinimumCase &c : kTableCases) {
        for (const QString &font : {QStringLiteral("application font"), QStringLiteral("test font")}) {
            IndustrialKnob knob;
            configureMinimumCase(knob, c, font);
            const int pixelSize7pt = internal::minimumReadoutPixelSize(knob.logicalDpiY());
            const int hint = knob.minimumSizeHint().width();
            if (!internal::IndustrialKnobTestAccess::lastMinimumReadoutDecided(knob)) {
                continue;
            }
            ++checked;
            const QString where = QStringLiteral("%1, %2: minimum %3: ").arg(QLatin1String(c.name), font).arg(hint);
            QVERIFY2(readoutFitsAt(knob, pixelSize7pt, expectedPodWidth(knob, hint)),
                     qPrintable(where + QStringLiteral("the readout does not fit at 7 pt")));
            QVERIFY2(!readoutFitsAt(knob, pixelSize7pt, expectedPodWidth(knob, hint - 1)),
                     qPrintable(where + QStringLiteral("the readout fits at %1").arg(hint - 1)));
        }
    }
    QVERIFY2(checked > 0, "no configuration whose minimum the readout decides");
}

// #226 (c): the four-digit labels of 0-8000 next to 3 and 9 o'clock (7200 and 1600) are drawn, and kept clear of the
// ticks, from the minimum up
void tst_IndustrialKnob::fourDigitLabelsAtThreeAndNineOClock()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 8000.0);
    knob.setUnit(QStringLiteral("RPM"));
    const QSize hint = knob.minimumSizeHint();
    for (const QSize &size : {QSize(160, 180), QSize(220, 240), QSize(300, 330), hint + QSize(200, 225)}) {
        knob.resize(size);
        const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
        const QPointF centre(layout.geometry.centerX, layout.geometry.centerY);
        for (const double side : {-90.0, 90.0}) {
            bool found = false;
            for (int i : layout.drawn) {
                const size_t k = static_cast<size_t>(i);
                if (layout.texts[k].size() < 4 || std::abs(layout.angles[k] - side) > 15.0) continue;
                found = true;
                const internal::LayoutRect &box = layout.boxes[k];
                const double gap = distanceToRect(centre, QRectF(box.x, box.y, box.w, box.h)) - layout.geometry.scaleRadius;
                QVERIFY2(gap >= kTickGap - 1e-9, qPrintable(QStringLiteral("%1x%2: \"%3\" %4 px from the ticks")
                                                                .arg(size.width()).arg(size.height())
                                                                .arg(layout.texts[k]).arg(gap, 0, 'f', 2)));
            }
            QVERIFY2(found, qPrintable(QStringLiteral("%1x%2: no four-digit label drawn near %3°")
                                           .arg(size.width()).arg(size.height()).arg(side)));
        }
    }
}

// #226: sizeHint() is the larger of 160 x 180 and minimumSizeHint(), in each dimension
void tst_IndustrialKnob::sizeHintCoversTheMinimum()
{
    IndustrialKnob standard;
    QCOMPARE(standard.sizeHint(), QSize(160, 180));
    IndustrialKnob rpm;
    rpm.setRange(0.0, 8000.0);
    rpm.setUnit(QStringLiteral("RPM"));
    QVERIFY(rpm.minimumSizeHint().width() < 160);
    QCOMPARE(rpm.sizeHint(), QSize(160, 180));

    IndustrialKnob wide;
    wide.setRange(-1e8, 1e8);
    wide.setPrecision(2);
    wide.setUnit(QStringLiteral("bar"));
    const QSize hint = wide.minimumSizeHint();
    QVERIFY2(hint.width() > 160, qPrintable(QStringLiteral("minimum %1 x %2").arg(hint.width()).arg(hint.height())));
    QCOMPARE(wide.sizeHint(), hint.expandedTo(QSize(160, 180)));
}

// #226: the search of the minimum goes past sizeHint() as far as 4096 px. A readout, or labels, that do not fit even
// there give 4096 with a warning
void tst_IndustrialKnob::minimumSearchStopsAtItsLimit()
{
    IndustrialKnob knob;
    knob.setUnit(QString(800, QLatin1Char('M')));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("IndustrialKnob.*4096")));
    QCOMPARE(knob.minimumSizeHint(), QSize(4096, (4096 * 9 + 7) / 8));
    QCOMPARE(knob.sizeHint(), QSize(4096, (4096 * 9 + 7) / 8));

    // Labels that do not fit even there, without the pod: a letter spacing far wider than any dial
    IndustrialKnob labels;
    labels.setValueDisplayVisible(false);
    QFont spaced = labels.font();
    spaced.setLetterSpacing(QFont::AbsoluteSpacing, 5000.0);
    labels.setFont(spaced);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("IndustrialKnob.*labels.*4096")));
    QCOMPARE(labels.minimumSizeHint(), QSize(4096, (4096 * 9 + 7) / 8));
    QCOMPARE(labels.sizeHint(), QSize(4096, (4096 * 9 + 7) / 8));
}

// #226, #243: from minimumSizeHint() up at least a third of the pointer lies beyond the disc of the state mark
// (pointerShareBeyondTheDisc(), the formula of this test, on the dial radius of the test hook): at the sizes of the
// table, and at every height from that of the minimum to the one from which the dial no longer grows, for the widths
// next to the minimum. The default configuration and the full turn, without the pod as the test of the mark, too
void tst_IndustrialKnob::pointerVisibleBeyondTheDiscFromTheMinimumUp()
{
    std::vector<MinimumCase> cases(std::begin(kTableCases), std::end(kTableCases));
    cases.push_back({"0-100 %, no pod", 0.0, 100.0, 0, "%", 0, false});
    for (const MinimumCase &c : cases) {
        for (const QString &font : {QStringLiteral("application font"), QStringLiteral("test font")}) {
            IndustrialKnob knob;
            configureMinimumCase(knob, c, font);
            const QSize hint = knob.minimumSizeHint();
            std::vector<QSize> sizes;
            for (const QSize &extra : kMinimumExtras) sizes.push_back(hint + extra);
            for (int width = hint.width(); width <= hint.width() + 6; ++width) {
                const int lowest = (width * 9 + 7) / 8;
                const int tallest = std::max(lowest, static_cast<int>(std::ceil(width / internal::kKnobSideOfHeight)));
                for (int height = lowest; height <= tallest + 2; ++height) sizes.emplace_back(width, height);
            }
            for (const QSize &size : sizes) {
                knob.resize(size);
                const double radius = internal::IndustrialKnobTestAccess::layout(knob).geometry.radius;
                QVERIFY2(pointerVisibleBeyondTheDisc(radius),
                         qPrintable(QStringLiteral("%1, %2, minimum %3 x %4, at %5 x %6: radius %7, %8 % of the pointer "
                                                   "beyond the disc")
                                        .arg(QLatin1String(c.name), font).arg(hint.width()).arg(hint.height())
                                        .arg(size.width()).arg(size.height()).arg(radius)
                                        .arg(100.0 * pointerShareBeyondTheDisc(radius), 0, 'f', 1)));
            }
        }
    }
}

// #226: labels that do not keep the ends at 160 px, where the readout fits, take the minimum past sizeHint() as a wide
// readout does: to the smallest width above 160 px at which they keep them. The configurations are found through the
// layout hook: at 160 px, at the height of the minimum or at the one from which the dial no longer grows, the knob
// leaves out the first or the last label, or draws one outside the widget or into the pod
void tst_IndustrialKnob::minimumGrowsPastTheSizeHintForTheLabels()
{
    using internal::IndustrialKnobTestAccess;
    const auto keepsTheEndsAt = [](IndustrialKnob &knob, int width, int height) {
        knob.resize(width, height);
        const IndustrialKnobTestAccess::Layout layout = IndustrialKnobTestAccess::layout(knob);
        const std::vector<int> &drawn = layout.drawn;
        const int last = static_cast<int>(layout.texts.size()) - 1;
        if (std::find(drawn.begin(), drawn.end(), 0) == drawn.end()
            || std::find(drawn.begin(), drawn.end(), last) == drawn.end()) {
            return false;
        }
        const QRectF keepOut = podKeepOut(layout.pod);
        const internal::LayoutRect podOut{keepOut.x(), keepOut.y(), keepOut.width(), keepOut.height()};
        return std::all_of(drawn.begin(), drawn.end(), [&](int i) {
            return internal::knobLabelInside(layout.ink[static_cast<size_t>(i)], width, height,
                                             layout.podVisible ? &podOut : nullptr);
        });
    };
    const int tallest160 = static_cast<int>(std::ceil(160 / internal::kKnobSideOfHeight));
    int checked = 0;
    for (const QString &font : {QStringLiteral("application font"), QStringLiteral("test font")}) {
        for (const bool pod : {true, false}) {
            for (const double maximum : {1e5, 1e6, 1e7, 1e8}) {
                for (const int precision : {0, 1, 2}) {
                    IndustrialKnob knob;
                    if (font == QLatin1String("test font")) knob.setFont(knobTestFont());
                    knob.setValueDisplayVisible(pod);
                    knob.setRange(0.0, maximum);
                    knob.setPrecision(precision);
                    const int pixelSize7pt = internal::minimumReadoutPixelSize(knob.logicalDpiY());
                    if (pod && !readoutFitsAt(knob, pixelSize7pt, expectedPodWidth(knob, 160))) continue;
                    if (keepsTheEndsAt(knob, 160, 180) && keepsTheEndsAt(knob, 160, tallest160)) continue;
                    ++checked;
                    const QSize hint = knob.minimumSizeHint();
                    const QString where = QStringLiteral("%1, %2, 0-%3, precision %4: minimum %5 x %6: ")
                                              .arg(font, pod ? QStringLiteral("pod") : QStringLiteral("no pod"))
                                              .arg(maximum).arg(precision).arg(hint.width()).arg(hint.height());
                    QVERIFY2(hint.width() > 160 && hint.width() < 4096,
                             qPrintable(where + QStringLiteral("the labels do not keep the ends at 160 px")));
                    QVERIFY2(widthKeepsTheEnds(knob, hint.width()),
                             qPrintable(where + QStringLiteral("the labels do not keep the ends there")));
                    QVERIFY2(!widthKeepsTheEnds(knob, hint.width() - 1),
                             qPrintable(where + QStringLiteral("the labels keep the ends at %1").arg(hint.width() - 1)));
                    QCOMPARE(knob.sizeHint(), hint);
                    qInfo("%s", qPrintable(where + QStringLiteral("the labels keep the ends from there")));
                }
            }
        }
    }
    QVERIFY2(checked > 0, "no configuration whose labels do not keep the ends at 160 px");
    qInfo("%d configurations whose labels need more than 160 px", checked);
}

// #226: the ink of the readout is measured on a raster once per text, font and DPR: a repaint of a text measured before
// measures nothing, a new value measures its text once
void tst_IndustrialKnob::repaintDoesNotMeasureTheReadoutAgain()
{
    using internal::IndustrialKnobTestAccess;
    IndustrialKnob knob;
    knob.resize(160, 180);
    knob.setValue(25.0);
    renderKnob(knob);
    const quint64 first = IndustrialKnobTestAccess::readoutInkMeasureCount(knob);
    QVERIFY(first > 0);
    renderKnob(knob);
    knob.update();
    renderKnob(knob);
    QCOMPARE(IndustrialKnobTestAccess::readoutInkMeasureCount(knob), first);
    knob.setValue(26.0);
    renderKnob(knob);
    QCOMPARE(IndustrialKnobTestAccess::readoutInkMeasureCount(knob), first + 1);
    knob.setValue(25.0);
    renderKnob(knob);
    QCOMPARE(IndustrialKnobTestAccess::readoutInkMeasureCount(knob), first + 1);
}

// #226: the optimised search gives the same minimum and, at every size, the same dial radius as the reference above,
// on every configuration of the table with both fonts (and so at the four DPRs of the ctest runs): at every size the
// search fitted the dial at, and at sizes from the minimum up as drawn
void tst_IndustrialKnob::searchEqualsTheReference()
{
    for (const MinimumCase &c : kTableCases) {
        for (const QString &font : {QStringLiteral("application font"), QStringLiteral("test font"),
                                    QStringLiteral("1.5x font"), QStringLiteral("2x font")}) {
            IndustrialKnob knob;
            configureMinimumCase(knob, c, font);
            const QString name = QStringLiteral("%1, %2").arg(QLatin1String(c.name), font);
            const QSize hint = knob.minimumSizeHint();
            QVERIFY2(hint.width() == reference::minimumWidth(knob),
                     qPrintable(name + QStringLiteral(": minimum %1, reference %2").arg(hint.width())
                                           .arg(reference::minimumWidth(knob))));
            // The radius at every size the search fitted the dial at
            const auto fitted = internal::IndustrialKnobTestAccess::lastMinimumFitted(knob);
            QVERIFY(!fitted.empty());
            for (const auto &f : fitted) {
                const double expected = reference::fittedGeometry(knob, f.width, f.height).radius;
                QVERIFY2(f.radius == expected, qPrintable(name + QStringLiteral(", search at %1x%2: radius %3, reference %4")
                                                                     .arg(f.width).arg(f.height).arg(f.radius, 0, 'g', 17)
                                                                     .arg(expected, 0, 'g', 17)));
            }
            for (const QSize &extra : kMinimumExtras) {
                for (const QSize &size : {hint + extra, QSize(hint.width() + extra.width(),
                                                              static_cast<int>(std::ceil((hint.width() + extra.width())
                                                                                         / internal::kKnobSideOfHeight)))}) {
                    knob.resize(size);
                    const double radius = internal::IndustrialKnobTestAccess::layout(knob).geometry.radius;
                    const double expected = reference::fittedGeometry(knob, size.width(), size.height()).radius;
                    QVERIFY2(radius == expected, qPrintable(name + QStringLiteral(", %1x%2: radius %3, reference %4")
                                                                      .arg(size.width()).arg(size.height())
                                                                      .arg(radius, 0, 'g', 17).arg(expected, 0, 'g', 17)));
                }
            }
        }
    }
}

// #226: the test font of the knob is a font of its own wherever one of its families is installed: it resolves to its
// family, not to the system font, as DejaVu Serif did on macOS. Without any of them (no font installed: Linux under
// tools/nofont-env.sh) every family resolves to the same box glyphs
void tst_IndustrialKnob::knobTestFontResolvesToItsFamily()
{
    const QStringList installed = QFontDatabase::families();
    const bool familyInstalled = std::any_of(std::begin(kKnobTestFamilies), std::end(kKnobTestFamilies),
                                             [&](const char *family) { return installed.contains(QLatin1String(family)); });
    const QFont font = knobTestFont();
    const QString resolved = QFontInfo(font).family();
    QVERIFY2(!familyInstalled || resolved == font.family(),
             qPrintable(QStringLiteral("test font %1 resolves to %2").arg(font.family(), resolved)));
}

// #226: Qt::AlignCenter centres the advance of a text, which holds the letter spacing after its last character, while
// boundingRect() and the ink do not: with letter spacing the knob centres its labels without that trailing spacing,
// taken from the metrics. The ink of each label against the centre of its box, with the spacing of the row and without
// it, at a size where both fonts get the same dial: the two offsets differ by 1.5 device px at most (the shift of the
// text rounded to a device pixel, 0.5; the centres of the ink on half pixels, 0.5; the glyphs at other subpixel
// positions, 0.5). With the trailing spacing in the centring they differ by half of it, 3 logical px here
void tst_IndustrialKnob::labelInkCentredDespiteTheLetterSpacing_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<double>("spacing");
    QTest::newRow("percentage 300 %") << static_cast<int>(QFont::PercentageSpacing) << 300.0;
    QTest::newRow("absolute 6 px") << static_cast<int>(QFont::AbsoluteSpacing) << 6.0;
}

void tst_IndustrialKnob::labelInkCentredDespiteTheLetterSpacing()
{
    QFETCH(int, type);
    QFETCH(double, spacing);
    if (metricsWithoutLetterSpacing()) QIW_SKIP(kQt62LetterSpacingSkip);
    // The offset of the ink centre of every label drawn from the centre of its box, in device px, by text
    const auto offsets = [](IndustrialKnob &knob, int *labelPixelSize) {
        const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(knob);
        *labelPixelSize = layout.geometry.labelFontPx;
        const double dpr = knob.devicePixelRatioF();
        std::vector<QRect> ink(layout.drawn.size());
        for (const QPoint &p : pixelsOf(knob, [](IndustrialKnob &k, const QColor &c) { k.setTextColor(c); })) {
            const QPointF centre = QPointF(p.x() + 0.5, p.y() + 0.5) / dpr;
            size_t nearest = 0;
            double nearestDistance = std::numeric_limits<double>::infinity();
            for (size_t j = 0; j < layout.drawn.size(); ++j) {
                const internal::LayoutRect &box = layout.boxes[static_cast<size_t>(layout.drawn[j])];
                const double d = distanceToRect(centre, QRectF(box.x, box.y, box.w, box.h));
                if (d < nearestDistance) {
                    nearestDistance = d;
                    nearest = j;
                }
            }
            ink[nearest] |= QRect(p, QSize(1, 1));
        }
        std::map<QString, double> out;
        for (size_t j = 0; j < layout.drawn.size(); ++j) {
            const internal::LayoutRect &box = layout.boxes[static_cast<size_t>(layout.drawn[j])];
            if (ink[j].isEmpty()) continue;
            out[layout.texts[static_cast<size_t>(layout.drawn[j])]] =
                (ink[j].left() + ink[j].right() + 1) * 0.5 - (box.x + box.w * 0.5) * dpr;
        }
        return out;
    };
    QFont spaced = knobTestFont();
    spaced.setLetterSpacing(static_cast<QFont::SpacingType>(type), spacing);
    QFont plain = knobTestFont();
    plain.setLetterSpacing(QFont::PercentageSpacing, 100.0);
    IndustrialKnob withSpacing;
    withSpacing.setFont(spaced);
    withSpacing.setValueDisplayVisible(false);
    withSpacing.resize(400, 450);
    IndustrialKnob without;
    without.setFont(plain);
    without.setValueDisplayVisible(false);
    without.resize(400, 450);
    int spacedSize = 0;
    int plainSize = 0;
    const std::map<QString, double> spacedOffsets = offsets(withSpacing, &spacedSize);
    const std::map<QString, double> plainOffsets = offsets(without, &plainSize);
    QCOMPARE(spacedSize, plainSize);
    QVERIFY(!spacedOffsets.empty());
    // The box of each label is at most as wide as the advance without the trailing spacing
    QFont labelFont = spaced;
    labelFont.setPixelSize(spacedSize);
    labelFont.setBold(true);
    const QFontMetricsF fm(labelFont);
    const internal::IndustrialKnobTestAccess::Layout layout = internal::IndustrialKnobTestAccess::layout(withSpacing);
    for (size_t i = 0; i < layout.texts.size(); ++i) {
        const QString &text = layout.texts[i];
        const double end = fm.horizontalAdvance(text) - trailingSpacing(text, labelFont);
        QVERIFY2(layout.boxes[i].w <= end + 1e-9,
                 qPrintable(QStringLiteral("label %1: box %2 px wide, the advance without the trailing spacing %3")
                                .arg(text).arg(layout.boxes[i].w).arg(end)));
    }
    for (const auto &[text, offset] : spacedOffsets) {
        const auto other = plainOffsets.find(text);
        QVERIFY2(other != plainOffsets.end(), qPrintable(QStringLiteral("label %1 drawn only with the spacing").arg(text)));
        QVERIFY2(std::abs(offset - other->second) <= 1.5 + 1e-9,
                 qPrintable(QStringLiteral("label %1: ink centre %2 device px from the box centre with the spacing, %3 "
                                           "without")
                                .arg(text).arg(offset, 0, 'f', 2).arg(other->second, 0, 'f', 2)));
    }
}

QTEST_MAIN(tst_IndustrialKnob)
void tst_IndustrialKnob::scaleLabelsKeepMinimumGap_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("height");
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("discreteSteps"); // 0: continuous mode

    // The configurations measured for #60, default 270-degree arc
    struct Range { const char *name; double min; double max; };
    const Range ranges[] = {{"0-100000", 0.0, 100000.0}, {"0-10000000", 0.0, 10000000.0}, {"0-100", 0.0, 100.0},
                            {"-1000-1000", -1000.0, 1000.0}, {"0-8000", 0.0, 8000.0}};
    const QSize sizes[] = {{80, 90}, {100, 120}, {160, 180}, {220, 240}, {300, 340}};
    for (const QSize &size : sizes) {
        for (const Range &r : ranges) {
            QTest::addRow("%dx%d, %s", size.width(), size.height(), r.name)
                << size.width() << size.height() << r.min << r.max << 0;
        }
        for (int steps : {5, 11, 21, 41}) {
            QTest::addRow("%dx%d, %d discrete steps", size.width(), size.height(), steps)
                << size.width() << size.height() << 0.0 << 100.0 << steps;
        }
    }
}

// #60(b): the labels the selection of #50 chooses, and no others, are drawn, and each keeps the
// minimum gap. Label pixels are those that change with textColor while the value display is
// hidden. They are grouped into clusters as in tst_RadialGauge::scaleLabelsKeepMinimumGap(): two
// labels closer than the minimum merge into one cluster, larger than any label drawn alone.
// Without fonts every glyph is a box far from its neighbours, hence a cluster of its own: all the
// ink must then lie inside the selected labels, and every selected label must have ink.
void tst_IndustrialKnob::scaleLabelsKeepMinimumGap()
{
    QFETCH(int, width);
    QFETCH(int, height);
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, discreteSteps);

    IndustrialKnob knob;
    knob.setRange(minimum, maximum);
    if (discreteSteps > 0) {
        knob.setMode(IndustrialKnob::KnobMode::Discrete);
        knob.setDiscreteSteps(discreteSteps);
    }
    knob.setValueDisplayVisible(false);
    knob.setValue(minimum);
    knob.resize(width, height);
    knob.setTextColor(Qt::white);
    const QImage white = FontTest::render(knob);
    knob.setTextColor(Qt::red);
    const QImage red = FontTest::render(knob);
    const qreal dpr = knob.grab().devicePixelRatio();

    const ScaleLabels labels = scaleLabelsOf(knob);
    const int last = static_cast<int>(labels.boxes.size()) - 1;
    // #170: both ends of the scale from minimumSizeHint() up
    if (width >= knob.minimumSizeHint().width() && height >= knob.minimumSizeHint().height()) {
        QVERIFY2(std::find(labels.selection.drawn.begin(), labels.selection.drawn.end(), 0) != labels.selection.drawn.end(),
                 "the first label is not selected");
        QVERIFY2(std::find(labels.selection.drawn.begin(), labels.selection.drawn.end(), last) != labels.selection.drawn.end(),
                 "the last label is not selected");
    }

    QVector<QPoint> ink;
    for (int y = 0; y < white.height(); ++y) {
        for (int x = 0; x < white.width(); ++x) {
            if (white.pixel(x, y) != red.pixel(x, y)) {
                ink.append(QPoint(x, y));
            }
        }
    }
    const double threshold = (labels.minGap - 1.0) * dpr;
    const QVector<QRect> clusters = LabelInk::inkClusters(ink, threshold);

    QSize largest;
    for (int i : labels.selection.drawn) {
        largest = largest.expandedTo(LabelInk::inkBoxAlone(labels.texts[static_cast<size_t>(i)], labels.font, dpr).size());
    }
    const int tolerance = static_cast<int>(std::ceil(dpr));

    // 1 px logical allowed for glyphs that exceed the font bounding rectangle the layout uses
    auto holds = [&](int label, const QRect &c) {
        const internal::LayoutRect &b = labels.boxes[static_cast<size_t>(label)];
        const QPointF centre = QRectF(c).center() / dpr;
        return centre.x() >= b.x - 1.0 && centre.x() <= b.right() + 1.0 && centre.y() >= b.y - 1.0 && centre.y() <= b.bottom() + 1.0;
    };
    std::set<int> drawn;
    for (const QRect &c : clusters) {
        QVERIFY2(c.width() <= largest.width() + tolerance && c.height() <= largest.height() + tolerance,
                 qPrintable(QStringLiteral("label ink %1x%2 at (%3, %4) is larger than the largest label alone %5x%6: "
                                           "labels closer than %7 device px (minimum gap %8 px, DPR %9)")
                                .arg(c.width()).arg(c.height()).arg(c.x()).arg(c.y())
                                .arg(largest.width()).arg(largest.height()).arg(threshold).arg(labels.minGap).arg(dpr)));
        bool inSelectedLabel = false;
        for (int i : labels.selection.drawn) {
            if (holds(i, c)) {
                drawn.insert(i);
                inSelectedLabel = true;
            }
        }
        QVERIFY2(inSelectedLabel, qPrintable(QStringLiteral("ink %1x%2 at (%3, %4) outside every selected label (step %5)")
                                                 .arg(c.width()).arg(c.height()).arg(c.x()).arg(c.y()).arg(labels.selection.step)));
    }
    for (int i : labels.selection.drawn) {
        QVERIFY2(drawn.count(i) == 1, qPrintable(QStringLiteral("label %1 (\"%2\") is selected but not drawn")
                                                     .arg(i).arg(labels.texts[static_cast<size_t>(i)])));
    }
}

// #182: in read-only every key, a drag and the wheel change nothing and emit nothing; keys and presses reach the
// parent, the wheel is ignored. The knob keeps the focus and setValue() still works. Off again, the same input acts
void tst_IndustrialKnob::readOnlyIgnoresTheOperatorInput()
{
    RecordingParent parent;
    parent.resize(300, 300);
    auto *knob = new IndustrialKnob(&parent);
    knob->setRange(0.0, 100.0);
    knob->setStep(1.0);
    knob->setWheelEnabled(true);
    knob->resize(220, 240);
    parent.show();
    QVERIFY(QTest::qWaitForWindowExposed(&parent));
    const DrawnDial dial = drawnDialOf(*knob);
    QVERIFY(dial.radius > 20.0);
    QVERIFY(focusOn(*knob));

    knob->setValue(50.0);
    QSignalSpy readOnly(knob, &IndustrialKnob::readOnlyChanged);
    QVERIFY(!knob->isReadOnly());
    knob->setReadOnly(true);
    knob->setReadOnly(true);
    QVERIFY(knob->isReadOnly());
    QCOMPARE(readOnly.count(), 1);
    QCOMPARE(readOnly.at(0).at(0).toBool(), true);

    QSignalSpy changed(knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(knob, &IndustrialKnob::valueCommitted);
    for (const Qt::Key key : {Qt::Key_Up, Qt::Key_Down, Qt::Key_Left, Qt::Key_Right, Qt::Key_PageUp, Qt::Key_PageDown,
                              Qt::Key_Home, Qt::Key_End}) {
        const int before = parent.keyPresses;
        QTest::keyClick(knob, key);
        QVERIFY2(parent.keyPresses == before + 1,
                 qPrintable(QStringLiteral("key %1 did not reach the parent").arg(QKeySequence(key).toString())));
    }
    QTest::mousePress(knob, Qt::LeftButton, Qt::NoModifier, dialPoint(dial, 0.0).toPoint());
    QCOMPARE(parent.mousePresses, 1);
    sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 45.0));
    sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 90.0));
    sendMouse(*knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    QVERIFY(!sendWheel(*knob, 120));
    QVERIFY(!sendWheel(*knob, -240));
    QCOMPARE(knob->value(), 50.0);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(committed.count(), 0);
    QVERIFY(knob->hasFocus());

    knob->setValue(60.0);
    QCOMPARE(knob->value(), 60.0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(committed.count(), 0);

    // Control: off again, the same input reaches the knob and acts
    knob->setReadOnly(false);
    QCOMPARE(readOnly.count(), 2);
    const int keysBefore = parent.keyPresses;
    QTest::keyClick(knob, Qt::Key_Up);
    QCOMPARE(knob->value(), 61.0);
    QCOMPARE(parent.keyPresses, keysBefore);
    QVERIFY(sendWheel(*knob, 120));
    QCOMPARE(knob->value(), 62.0);
    knob->setValue(50.0);
    QTest::mousePress(knob, Qt::LeftButton, Qt::NoModifier, dialPoint(dial, 0.0).toPoint());
    QCOMPARE(parent.mousePresses, 1);
    sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 45.0));
    sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 90.0));
    sendMouse(*knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    QVERIFY2(std::abs(knob->value() - 83.3) < 1.0, qPrintable(QString::number(knob->value())));
}

void tst_IndustrialKnob::readOnlyEndsTheRunningAction_data()
{
    QTest::addColumn<bool>("drag");
    QTest::newRow("drag") << true;
    QTest::newRow("held key") << false;
}

// #182, #243: read-only turned on during a drag or a held key ends it there, without a commit (a decision of the
// application): the value goes back to where the action started. What follows does nothing
void tst_IndustrialKnob::readOnlyEndsTheRunningAction()
{
    QFETCH(bool, drag);

    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setStep(0.01);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);
    knob.setValue(50.0);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);

    if (drag) {
        sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 45.0));
    } else {
        sendKey(knob, QEvent::KeyPress, Qt::Key_PageUp, false);
        sendKey(knob, QEvent::KeyPress, Qt::Key_PageUp, true);
    }
    const double moved = knob.value();
    QVERIFY(moved > 50.0);
    QCOMPARE(committed.count(), 0);

    knob.setReadOnly(true);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(knob.value(), 50.0);

    if (drag) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 90.0));
        sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    } else {
        sendKey(knob, QEvent::KeyPress, Qt::Key_PageUp, true);
        sendKey(knob, QEvent::KeyRelease, Qt::Key_PageUp, false);
    }
    QCOMPARE(knob.value(), 50.0);
    QCOMPARE(committed.count(), 0);
}

void tst_IndustrialKnob::stateMarkStandsOnADiscAtTheCentreOfTheCap_data()
{
    QTest::addColumn<QSize>("size"); // QSize(): minimumSizeHint(), or the size of the regime
    QTest::addColumn<int>("regime"); // 0: the size given; else the size found for that regime of the mark (CapRegime)
    QTest::addColumn<double>("value");
    QTest::addColumn<bool>("disabled"); // false: the padlock of read-only
    QTest::addColumn<bool>("testFont"); // the wider test font of #226 (the minimum of a wide font)
    // The three regimes of the side of the mark, at sizes found through the test hook (#226: the dial radius depends
    // on the labels, so a fixed size can move from one regime to another): 45 % of the cap, the minimum of 12 px, and
    // 80 % of the cap, under the minimum size of the knob
    struct Row {
        const char *name;
        QSize size;
        int regime;
    };
    const Row rows[] = {{"220x240", QSize(220, 240), 0},
                        {"160x180", QSize(160, 180), 0},
                        {"minimum", QSize(), 0},
                        {"minimum, test font", QSize(), 0},
                        {"48x54", QSize(48, 54), 0},
                        {"45 % of the cap", QSize(), static_cast<int>(CapRegime::Proportional)},
                        {"12 px", QSize(), static_cast<int>(CapRegime::Minimum)},
                        {"80 % of the cap", QSize(), static_cast<int>(CapRegime::Maximum)}};
    for (const Row &row : rows) {
        // 63.15: the pointer towards an upper corner of the padlock
        for (const double value : {0.0, 50.0, 63.15, 100.0}) {
            for (const bool disabled : {false, true}) {
                QTest::addRow("%s, value %g, %s", row.name, value, disabled ? "disabled" : "read-only")
                    << row.size << row.regime << value << disabled
                    << (QByteArray(row.name) == QByteArrayLiteral("minimum, test font"));
            }
        }
    }
}

// #182, #243: read-only draws a padlock, disabled a ⊘, at the centre of the cap (the inner face): as high as 45 % of
// the cap, at least 12 px and at most 80 % of the cap, on a disc of knobColor() that covers the inner end of the
// pointer, so the contrast does not depend on the pointer under it. The pointer stays visible outside the disc. The
// knob is not greyed out: nothing outside the disc changes. Disabled and read-only together draw the ⊘ only, and
// turning the state off gives the same pixels as before
void tst_IndustrialKnob::stateMarkStandsOnADiscAtTheCentreOfTheCap()
{
    QFETCH(QSize, size);
    QFETCH(int, regime);
    QFETCH(double, value);
    QFETCH(bool, disabled);
    QFETCH(bool, testFont);

    IndustrialKnob knob;
    if (testFont) knob.setFont(knobTestFont());
    knob.setRange(0.0, 100.0);
    knob.setValueDisplayVisible(false);
    // No focus: a disable takes the focus away, and with it the focus ring, which is not what is checked here
    knob.setFocusPolicy(Qt::NoFocus);
    if (regime != 0) {
        size = sizeOfCapRegime(knob, static_cast<CapRegime>(regime));
        QVERIFY2(size.isValid(), "no size of the knob, drawn, has a cap in that regime");
    }
    knob.resize(size.isValid() ? size : knob.minimumSizeHint());
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const QColor knobColor = knob.knobColor();
    const QColor scaleColor = knob.scaleColor();
    const DrawnDial dial = drawnDialOf(knob);
    knob.setKnobColor(knobColor);
    knob.setScaleColor(scaleColor);
    QVERIFY(dial.grip > 5.0);
    const qreal dpr = knob.devicePixelRatioF();

    knob.setValue(value);
    const QVector<QPoint> pointer = pointerPixels(knob);
    QVERIFY(!pointer.isEmpty());
    const QImage normal = renderKnob(knob);
    const auto setState = [&](bool on) {
        if (disabled) {
            knob.setEnabled(!on);
        } else {
            knob.setReadOnly(on);
        }
    };
    setState(true);
    const QImage marked = renderKnob(knob);
    // The ink of the mark: the pixels that change with textColor()
    const QColor text = knob.textColor();
    knob.setTextColor(QColor(255 - text.red(), 255 - text.green(), 255 - text.blue()));
    const QImage inverted = renderKnob(knob);
    knob.setTextColor(text);

    // The side of the mark by the formula of this test, from the cap of the dial the test hook reports (the inner face,
    // capOfRadius()): 45 % of the cap, at least 12 px, at most 80 %. The box of the mark the knob reports must have it
    const internal::KnobScaleGeometry geometry = internal::IndustrialKnobTestAccess::layout(knob).geometry;
    const double cap = capOfRadius(geometry.radius);
    const double side = std::min(std::max(0.45 * cap, 12.0), 0.80 * cap);
    const QString where = QStringLiteral("%1x%2, cap %3 px: ").arg(knob.width()).arg(knob.height()).arg(cap, 0, 'f', 2);
    if (regime != 0) {
        QVERIFY2(capInRegime(cap, static_cast<CapRegime>(regime)), qPrintable(where + QStringLiteral("out of the regime")));
    }
    const QRectF box = disabled ? internal::IndustrialKnobTestAccess::disabledMarkRect(knob)
                                : internal::IndustrialKnobTestAccess::padlockRect(knob);
    const double expectedWidth = disabled ? side : side * 0.714;
    QVERIFY2(std::abs(box.height() - side) < 1e-9 && std::abs(box.width() - expectedWidth) < 1e-9
                 && std::abs(box.center().x() - geometry.centerX) < 1e-9 && std::abs(box.center().y() - geometry.centerY) < 1e-9,
             qPrintable(where + QStringLiteral("box of the mark %1 x %2 at (%3, %4); expected %5 x %6 at the centre (%7, %8)")
                                    .arg(box.width()).arg(box.height()).arg(box.center().x()).arg(box.center().y())
                                    .arg(expectedWidth).arg(side).arg(geometry.centerX).arg(geometry.centerY)));
    const std::pair<QPointF, double> disc = internal::IndustrialKnobTestAccess::stateMarkDisc(knob);
    const QPointF centre = disc.first;
    const double discRadius = disc.second;
    QVERIFY2(std::hypot(centre.x() - dial.center.x(), centre.y() - dial.center.y()) < 1.0, "the disc is not at the centre");
    QVERIFY2(discRadius > side * 0.5 && discRadius < side * 0.65, qPrintable(QStringLiteral("disc radius %1, mark %2").arg(discRadius).arg(side)));

    const auto isInk = [&](const QPointF &logical) {
        const QPoint p(static_cast<int>(std::floor(logical.x() * dpr)), static_cast<int>(std::floor(logical.y() * dpr)));
        return marked.pixel(p) != inverted.pixel(p);
    };
    QRect inkBox;
    int changed = 0;
    int contrasting = 0; // Ink that differs from the disc in lightness, not only in hue (#182: never a tint)
    for (int y = 0; y < marked.height(); ++y) {
        for (int x = 0; x < marked.width(); ++x) {
            const QPoint p(x, y);
            const double distance = distanceOf(p, centre, dpr);
            if (marked.pixel(p) != normal.pixel(p)) {
                ++changed;
                QVERIFY2(distance <= discRadius + 1.0,
                         qPrintable(QStringLiteral("pixel (%1, %2) changes at %3 px from the centre, outside the disc of %4 px")
                                        .arg(x).arg(y).arg(distance).arg(discRadius)));
            }
            if (distance > discRadius + 1.0) {
                continue;
            }
            if (marked.pixel(p) != inverted.pixel(p)) {
                inkBox |= QRect(p, QSize(1, 1));
                contrasting += std::abs(lightness(marked.pixel(p)) - lightness(knobColor.rgb())) >= 0.25 ? 1 : 0;
            } else if (distance <= discRadius - 1.0) {
                QVERIFY2(marked.pixel(p) == knobColor.rgb(),
                         qPrintable(QStringLiteral("pixel (%1, %2) inside the disc is neither the mark nor knobColor").arg(x).arg(y)));
            }
        }
    }
    QVERIFY(changed > 0);
    QVERIFY(!inkBox.isEmpty());
    const int area = static_cast<int>(std::round(dpr * dpr));
    QVERIFY2(contrasting >= 12 * area, qPrintable(QStringLiteral("%1 pixels of the mark differ in lightness by 0.25 or more").arg(contrasting)));
    // The mark drawn fills its box: each side of its ink within 1 device px of the box
    const QRectF boxDevice(box.topLeft() * dpr, box.bottomRight() * dpr);
    QVERIFY2(std::abs(inkBox.left() - boxDevice.left()) <= 1.0 && std::abs(inkBox.right() + 1 - boxDevice.right()) <= 1.0
                 && std::abs(inkBox.top() - boxDevice.top()) <= 1.0 && std::abs(inkBox.bottom() + 1 - boxDevice.bottom()) <= 1.0,
             qPrintable(where + QStringLiteral("ink of the mark x %1-%2, y %3-%4 device px; box x %5-%6, y %7-%8")
                                    .arg(inkBox.left()).arg(inkBox.right() + 1).arg(inkBox.top()).arg(inkBox.bottom() + 1)
                                    .arg(boxDevice.left(), 0, 'f', 2).arg(boxDevice.right(), 0, 'f', 2)
                                    .arg(boxDevice.top(), 0, 'f', 2).arg(boxDevice.bottom(), 0, 'f', 2)));

    // The shape, not only a blot: the ⊘ has its ring, its bar and two empty halves; the padlock its body and the hole of
    // its shackle. The empty halves and the hole, and the pointer visible outside the disc, are guaranteed from
    // minimumSizeHint() up (as the rule of #44 for the labels): below it the mark keeps its 12 px, or 80 % of the cap,
    // and its disc may cover the pointer
    const bool fullCriterion = knob.width() >= knob.minimumSizeHint().width() && knob.height() >= knob.minimumSizeHint().height();
    const double s = box.height();
    if (disabled) {
        const double ring = s * 0.42; // The centre line of the ring
        for (const QPointF &d : {QPointF(0.0, -ring), QPointF(0.0, ring), QPointF(-ring, 0.0), QPointF(ring, 0.0), QPointF(0.0, 0.0)}) {
            QVERIFY2(isInk(centre + d), qPrintable(QStringLiteral("no ink at (%1, %2) from the centre").arg(d.x()).arg(d.y())));
        }
        for (const QPointF &d : {QPointF(s * 0.156, -s * 0.156), QPointF(-s * 0.156, s * 0.156)}) {
            QVERIFY2(!fullCriterion || !isInk(centre + d), qPrintable(QStringLiteral("ink at (%1, %2) from the centre, in a half of the ⊘").arg(d.x()).arg(d.y())));
        }
    } else {
        QVERIFY2(isInk(QPointF(box.center().x(), box.top() + s * 0.71)), "no ink in the body of the padlock");
        QVERIFY2(!fullCriterion || !isInk(QPointF(box.center().x(), box.top() + s * 0.25)), "ink in the hole of the shackle");
    }

    // The pointer: covered inside the disc (checked above: knobColor or the mark there), unchanged and visible outside
    int outside = 0;
    for (const QPoint &p : pointer) {
        if (distanceOf(p, centre, dpr) > discRadius + 1.0) {
            ++outside;
            QVERIFY2(marked.pixel(p) == normal.pixel(p), qPrintable(QStringLiteral("the pointer changes at (%1, %2)").arg(p.x()).arg(p.y())));
        }
    }
    QVERIFY2(!fullCriterion || outside * 3 >= pointer.size(), qPrintable(QStringLiteral("%1 of %2 pointer pixels outside the disc").arg(outside).arg(pointer.size())));

    // Both states: the ⊘ only
    if (disabled) {
        knob.setReadOnly(true);
        QCOMPARE(renderKnob(knob), marked);
        knob.setReadOnly(false);
    } else {
        knob.setEnabled(false);
        const QImage both = renderKnob(knob);
        knob.setReadOnly(false);
        QCOMPARE(renderKnob(knob), both);
        knob.setReadOnly(true);
        knob.setEnabled(true);
        QCOMPARE(renderKnob(knob), marked); // The padlock again
    }
    setState(false);
    QCOMPARE(renderKnob(knob), normal);
}

// #243: a disabled knob takes no operator input, from the mouse, the keys, the wheel or assistive technology, and emits
// nothing; setValue() from the application still applies. Enabled again, the same input acts
void tst_IndustrialKnob::disabledIgnoresTheOperatorInput()
{
    RecordingParent parent;
    parent.resize(300, 300);
    auto *knob = new IndustrialKnob(&parent);
    knob->setRange(0.0, 100.0);
    knob->setStep(1.0);
    knob->setWheelEnabled(true);
    knob->resize(220, 240);
    parent.show();
    QVERIFY(QTest::qWaitForWindowExposed(&parent));
    const DrawnDial dial = drawnDialOf(*knob);
    QVERIFY(dial.radius > 20.0);
    QVERIFY(focusOn(*knob));
    knob->setValue(50.0);
    QAccessibleValueInterface *access = QAccessible::queryAccessibleInterface(knob)->valueInterface();
    QVERIFY(access);

    knob->setEnabled(false);
    QSignalSpy changed(knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(knob, &IndustrialKnob::valueCommitted);
    QSignalSpy active(knob, &IndustrialKnob::operatorActiveChanged);
    for (const Qt::Key key : {Qt::Key_Up, Qt::Key_Down, Qt::Key_PageUp, Qt::Key_Home, Qt::Key_End}) {
        sendKey(*knob, QEvent::KeyPress, key, false);
        sendKey(*knob, QEvent::KeyRelease, key, false);
    }
    sendMouse(*knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
    sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 90.0));
    sendMouse(*knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    sendWheel(*knob, 120);
    access->setCurrentValue(70.0);
    QCOMPARE(knob->value(), 50.0);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(active.count(), 0);
    QVERIFY(!knob->isOperatorActive());

    knob->setValue(60.0);
    QCOMPARE(knob->value(), 60.0);
    QCOMPARE(changed.count(), 1);

    // Control: enabled again, assistive technology and the keys act
    knob->setEnabled(true);
    access->setCurrentValue(70.0);
    QCOMPARE(knob->value(), 70.0);
    QCOMPARE(committed.count(), 1);
    sendKey(*knob, QEvent::KeyPress, Qt::Key_Up, false);
    sendKey(*knob, QEvent::KeyRelease, Qt::Key_Up, false);
    QCOMPARE(knob->value(), 71.0);
}

void tst_IndustrialKnob::applicationEndsTheActionWithoutACommit_data()
{
    QTest::addColumn<int>("ending"); // 0 the knob disabled, 1 its parent disabled, 2 setReadOnly(true)
    QTest::addColumn<int>("input");  // 0 a drag with the focus, 1 a drag without the focus, 2 a held key (focus)
    QTest::addColumn<bool>("moved"); // The action left the value elsewhere than where it started
    QTest::addColumn<bool>("readBack"); // setValue(20) during the action
    const char *endings[] = {"disabled", "parent disabled", "read-only"};
    const char *inputs[] = {"drag with focus", "drag without focus", "held key"};
    for (int ending = 0; ending < 3; ++ending) {
        for (int input = 0; input < 3; ++input) {
            for (const bool moved : {true, false}) {
                if (input == 2 && !moved) {
                    continue; // A held key moves the value
                }
                for (const bool readBack : {false, true}) {
                    QTest::addRow("%s, %s, %s%s", endings[ending], inputs[input], moved ? "moved" : "back to the start",
                                  readBack ? ", read back" : "")
                        << ending << input << moved << readBack;
                }
            }
        }
    }
}

// #243: disabling the knob (or a parent) and setReadOnly(true) are decisions of the application: an action running
// ends without a commit. The value goes back to where the action started, or to the value read back during it (#241),
// with valueChanged() if the value shown changes; operatorActiveChanged(false) comes last, and isOperatorActive() is
// already false in the slots. With the focus, Qt takes the focus away before the EnabledChange: that focus out is
// the disable, not an ordinary loss of focus (which commits). Without the focus, the action no longer stays running.
// Afterwards nothing of the old action acts, and setValue() applies at once
void tst_IndustrialKnob::applicationEndsTheActionWithoutACommit()
{
    QFETCH(int, ending);
    QFETCH(int, input);
    QFETCH(bool, moved);
    QFETCH(bool, readBack);
    const bool focused = input != 1;

    QWidget parent;
    parent.resize(300, 300);
    auto *knob = new IndustrialKnob(&parent);
    auto *other = new QLineEdit(&parent);
    other->move(0, 260);
    knob->setRange(0.0, 100.0);
    knob->setStep(1.0);
    knob->resize(220, 240);
    if (!focused) {
        knob->setFocusPolicy(Qt::NoFocus);
    }
    parent.show();
    QVERIFY(QTest::qWaitForWindowExposed(&parent));
    const DrawnDial dial = drawnDialOf(*knob);
    QVERIFY(dial.radius > 20.0);
    QVERIFY(focusOn(focused ? static_cast<QWidget &>(*knob) : static_cast<QWidget &>(*other)));
    knob->setValue(50.0);

    ActionLog log(*knob);
    if (input == 2) {
        sendKey(*knob, QEvent::KeyPress, Qt::Key_Up, false);
        sendKey(*knob, QEvent::KeyPress, Qt::Key_Up, true);
    } else {
        sendMouse(*knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
        sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 30.0));
        if (!moved) {
            sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 0.0));
        }
    }
    QVERIFY(knob->isOperatorActive());
    QCOMPARE(knob->value() != 50.0, moved);
    const double operatorValue = knob->value();
    if (readBack) {
        knob->setValue(20.0);
        QCOMPARE(knob->value(), operatorValue); // Held (#241)
    }
    log.take();

    switch (ending) {
    case 0: QVERIFY(ActionTest::disable(*knob, *knob, focused)); break;
    case 1: QVERIFY(ActionTest::disable(*knob, parent, focused)); break;
    default: knob->setReadOnly(true); break;
    }
    const double expected = readBack ? 20.0 : 50.0;
    QCOMPARE(knob->value(), expected);
    QVERIFY(!knob->isOperatorActive());
    const QString back = expected != operatorValue ? QStringLiteral("changed %1 (off); ").arg(expected) : QString();
    QCOMPARE(log.take(), back + QStringLiteral("active false (off)"));

    // What is left of the old action does nothing
    if (input == 2) {
        sendKey(*knob, QEvent::KeyPress, Qt::Key_Up, true);
        sendKey(*knob, QEvent::KeyRelease, Qt::Key_Up, false);
    } else {
        sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 60.0));
        sendMouse(*knob, QEvent::MouseButtonRelease, dialPoint(dial, 60.0));
    }
    QCOMPARE(knob->value(), expected);
    QCOMPARE(log.take(), QString());

    // Enabled (or writable) again: no action is left, and a value read back applies at once
    if (ending == 2) {
        knob->setReadOnly(false);
    } else {
        parent.setEnabled(true);
        knob->setEnabled(true);
    }
    QVERIFY(!knob->isOperatorActive());
    knob->setValue(70.0);
    QCOMPARE(knob->value(), 70.0);
    QCOMPARE(log.take(), QStringLiteral("changed 70 (off)"));
}

// #243: assistive technology reads the disabled state (Qt sets it from isEnabled()), and read-only too when both
void tst_IndustrialKnob::disabledStateForAssistiveTechnology()
{
    IndustrialKnob knob;
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(&knob);
    QVERIFY(iface);
    QVERIFY(!iface->state().disabled);
    knob.setEnabled(false);
    QVERIFY(iface->state().disabled);
    QVERIFY(!iface->state().readOnly);
    knob.setReadOnly(true);
    QVERIFY(iface->state().disabled);
    QVERIFY(iface->state().readOnly);
    knob.setEnabled(true);
    QVERIFY(!iface->state().disabled);
    QVERIFY(iface->state().readOnly);
}

// #182: the limits read are those set, within the range; without limits, the range. valueLimitsChanged() follows
// what is read, setRange() included. Invalid limits are ignored, and setting limits never changes the value
void tst_IndustrialKnob::valueLimitsReadWithinTheRange()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setValue(90.0);
    QCOMPARE(knob.valueLimitLow(), 0.0);
    QCOMPARE(knob.valueLimitHigh(), 100.0);
    QSignalSpy limits(&knob, &IndustrialKnob::valueLimitsChanged);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    const auto lastLimits = [&]() {
        return std::make_pair(limits.last().at(0).toDouble(), limits.last().at(1).toDouble());
    };

    knob.setValueLimits(20.0, 80.0);
    QCOMPARE(knob.valueLimitLow(), 20.0);
    QCOMPARE(knob.valueLimitHigh(), 80.0);
    QCOMPARE(limits.count(), 1);
    QCOMPARE(lastLimits(), std::make_pair(20.0, 80.0));
    QCOMPARE(knob.value(), 90.0);
    QCOMPARE(changed.count(), 0);
    knob.setValueLimits(20.0, 80.0);
    QCOMPARE(limits.count(), 1);

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (const auto &invalid : {std::make_pair(nan, 80.0), std::make_pair(20.0, inf), std::make_pair(-inf, 80.0),
                                std::make_pair(80.0, 20.0), std::make_pair(50.0, 50.0)}) {
        knob.setValueLimits(invalid.first, invalid.second);
        QCOMPARE(knob.valueLimitLow(), 20.0);
        QCOMPARE(knob.valueLimitHigh(), 80.0);
    }
    QCOMPARE(limits.count(), 1);

    knob.setRange(30.0, 70.0);
    QCOMPARE(knob.valueLimitLow(), 30.0);
    QCOMPARE(knob.valueLimitHigh(), 70.0);
    QCOMPARE(limits.count(), 2);
    QCOMPARE(lastLimits(), std::make_pair(30.0, 70.0));
    knob.setRange(0.0, 100.0); // The limits as set apply again in full
    QCOMPARE(knob.valueLimitLow(), 20.0);
    QCOMPARE(knob.valueLimitHigh(), 80.0);
    QCOMPARE(limits.count(), 3);
    knob.setRange(10.0, 100.0); // Moves the range, not the limits read
    QCOMPARE(limits.count(), 3);

    knob.setValueLimits(-50.0, 150.0);
    QCOMPARE(knob.valueLimitLow(), 10.0);
    QCOMPARE(knob.valueLimitHigh(), 100.0);
    QCOMPARE(limits.count(), 4);
    knob.setRange(0.0, 200.0);
    QCOMPARE(knob.valueLimitLow(), 0.0);
    QCOMPARE(knob.valueLimitHigh(), 150.0);
    QCOMPARE(limits.count(), 5);

    knob.clearValueLimits();
    QCOMPARE(knob.valueLimitLow(), 0.0);
    QCOMPARE(knob.valueLimitHigh(), 200.0);
    QCOMPARE(limits.count(), 6);
    knob.clearValueLimits();
    QCOMPARE(limits.count(), 6);
    knob.setRange(0.0, 100.0); // Without limits they are the range, and follow it
    QCOMPARE(knob.valueLimitHigh(), 100.0);
    QCOMPARE(limits.count(), 7);
    QCOMPARE(lastLimits(), std::make_pair(0.0, 100.0));
}

// #182: setValue() is bound by the range only: inside the scale and outside the limits, the value is kept as it is
// and drawn where it is, not at the limit
void tst_IndustrialKnob::setValueOutsideTheLimitsIsKept()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setValueLimits(20.0, 80.0);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
    knob.setValue(90.0);
    QCOMPARE(knob.value(), 90.0);
    knob.setValue(5.0);
    QCOMPARE(knob.value(), 5.0);
    knob.setValue(150.0);
    QCOMPARE(knob.value(), 100.0);
    knob.setValue(-1.0);
    QCOMPARE(knob.value(), 0.0);
    QCOMPARE(committed.count(), 0);

    knob.setValueDisplayVisible(false);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const QColor knobColor = knob.knobColor();
    const QColor scaleColor = knob.scaleColor();
    const DrawnDial dial = drawnDialOf(knob);
    knob.setKnobColor(knobColor);
    knob.setScaleColor(scaleColor);
    const qreal dpr = knob.devicePixelRatioF();
    for (const double value : {90.0, 5.0}) {
        knob.setValue(value);
        const QVector<QPoint> pointer = pointerPixels(knob);
        QVERIFY(!pointer.isEmpty());
        // The tip of the pointer: its pixel farthest from the centre
        QPoint tip = pointer.first();
        for (const QPoint &p : pointer) {
            if (distanceOf(p, dial.center, dpr) > distanceOf(tip, dial.center, dpr)) {
                tip = p;
            }
        }
        const double angle = angleOf(tip, dial.center, dpr);
        QVERIFY2(std::abs(angle - angleOfValue(knob, value)) < 3.0,
                 qPrintable(QStringLiteral("value %1: pointer at %2 degrees, expected %3")
                                .arg(value).arg(angle).arg(angleOfValue(knob, value))));
    }
}

// #182: keys and a drag never take the value outside the limits; Home/End go to the limits; a step that would
// cross a limit stops on it. Past a limit a drag holds the value there until the pointer comes back
void tst_IndustrialKnob::operatorInputStaysInsideTheLimits()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setStep(1.0);
    knob.setValueLimits(20.0, 80.0);
    struct Case { double from; Qt::Key key; double to; };
    for (const Case c : {Case{79.5, Qt::Key_Up, 80.0}, Case{80.0, Qt::Key_Up, 80.0}, Case{78.0, Qt::Key_PageUp, 80.0},
                         Case{50.0, Qt::Key_End, 80.0}, Case{20.5, Qt::Key_Down, 20.0}, Case{22.0, Qt::Key_PageDown, 20.0},
                         Case{50.0, Qt::Key_Home, 20.0}, Case{50.0, Qt::Key_Up, 51.0}, Case{50.0, Qt::Key_Left, 49.0}}) {
        knob.setValue(c.from);
        QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
        QTest::keyClick(&knob, c.key);
        const QString what = QStringLiteral("%1 from %2").arg(QKeySequence(c.key).toString()).arg(c.from);
        QVERIFY2(knob.value() == c.to, qPrintable(what + QStringLiteral(": %1, expected %2").arg(knob.value()).arg(c.to)));
        QVERIFY2(committed.count() == (c.to != c.from ? 1 : 0), qPrintable(what + QStringLiteral(": commits")));
    }

    knob.setStep(0.01);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
    // From 50 (0 degrees) up: 66.7 at 45 degrees, the limit from 64.8 degrees on, back to 66.7
    knob.setValue(50.0);
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 45.0));
    QVERIFY2(std::abs(knob.value() - 66.7) < 1.0, qPrintable(QString::number(knob.value())));
    for (const double angle : {90.0, 120.0, 90.0}) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle));
        QVERIFY2(knob.value() == 80.0, qPrintable(QStringLiteral("angle %1: %2").arg(angle).arg(knob.value())));
    }
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 45.0));
    QVERIFY2(std::abs(knob.value() - 66.7) < 1.0, qPrintable(QString::number(knob.value())));
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 45.0));
    QCOMPARE(committed.count(), 1);
    // And down to the low limit
    knob.setValue(50.0);
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
    for (const double angle : {-45.0, -90.0, -120.0}) {
        sendMouse(knob, QEvent::MouseMove, dialPoint(dial, angle));
    }
    QCOMPARE(knob.value(), 20.0);
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, -120.0));
    QCOMPARE(committed.count(), 2);
    QCOMPARE(committed.last().at(0).toDouble(), 20.0);
}

// #182: from a value outside the limits (set with setValue()), input towards them is applied, input further out is
// ignored and commits nothing
void tst_IndustrialKnob::fromOutsideTheLimitsOnlyInwardInputApplies()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setStep(1.0);
    knob.setValueLimits(20.0, 80.0);
    struct Case { double from; Qt::Key key; double to; };
    for (const Case c : {Case{90.0, Qt::Key_Up, 90.0}, Case{90.0, Qt::Key_PageUp, 90.0}, Case{90.0, Qt::Key_End, 90.0},
                         Case{90.0, Qt::Key_Down, 89.0}, Case{90.0, Qt::Key_PageDown, 85.0}, Case{90.0, Qt::Key_Home, 20.0},
                         Case{81.0, Qt::Key_PageDown, 76.0},
                         Case{10.0, Qt::Key_Down, 10.0}, Case{10.0, Qt::Key_PageDown, 10.0}, Case{10.0, Qt::Key_Home, 10.0},
                         Case{10.0, Qt::Key_Up, 11.0}, Case{10.0, Qt::Key_End, 80.0}}) {
        knob.setValue(c.from);
        QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
        QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
        QTest::keyClick(&knob, c.key);
        const QString what = QStringLiteral("%1 from %2").arg(QKeySequence(c.key).toString()).arg(c.from);
        QVERIFY2(knob.value() == c.to, qPrintable(what + QStringLiteral(": %1, expected %2").arg(knob.value()).arg(c.to)));
        QVERIFY2(committed.count() == (c.to != c.from ? 1 : 0), qPrintable(what + QStringLiteral(": commits")));
        QVERIFY2(changed.count() == (c.to != c.from ? 1 : 0), qPrintable(what + QStringLiteral(": changes")));
    }

    knob.setStep(0.01);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);
    knob.setValue(90.0); // At 108 degrees
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 108.0));
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 120.0)); // Further out: ignored
    QCOMPARE(knob.value(), 90.0);
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 90.0)); // Back past where it was: inward, applied
    QVERIFY2(std::abs(knob.value() - 83.3) < 1.0, qPrintable(QString::number(knob.value())));
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 0.0));
    QVERIFY2(std::abs(knob.value() - 50.0) < 1.0, qPrintable(QString::number(knob.value())));
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, 0.0));
    QCOMPARE(committed.count(), 1);
}

// #182: in Discrete mode the operator reaches only the steps inside the limits; setValue() keeps any step
void tst_IndustrialKnob::discreteModeReachesOnlyTheStepsInsideTheLimits()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    knob.setMode(IndustrialKnob::KnobMode::Discrete);
    knob.setDiscreteSteps(5); // 0, 25, 50, 75, 100
    knob.setStep(25.0);
    knob.setValueLimits(10.0, 60.0); // Steps inside: 25 and 50
    struct Case { double from; Qt::Key key; double to; };
    for (const Case c : {Case{50.0, Qt::Key_End, 50.0}, Case{50.0, Qt::Key_Up, 50.0}, Case{50.0, Qt::Key_Home, 25.0},
                         Case{25.0, Qt::Key_Down, 25.0}, Case{100.0, Qt::Key_Home, 25.0}, Case{100.0, Qt::Key_Down, 75.0},
                         Case{100.0, Qt::Key_Up, 100.0}, Case{0.0, Qt::Key_Up, 25.0}, Case{0.0, Qt::Key_End, 50.0}}) {
        knob.setValue(c.from);
        QCOMPARE(knob.value(), c.from);
        QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);
        QTest::keyClick(&knob, c.key);
        const QString what = QStringLiteral("%1 from %2").arg(QKeySequence(c.key).toString()).arg(c.from);
        QVERIFY2(knob.value() == c.to, qPrintable(what + QStringLiteral(": %1, expected %2").arg(knob.value()).arg(c.to)));
        QVERIFY2(committed.count() == (c.to != c.from ? 1 : 0), qPrintable(what + QStringLiteral(": commits")));
    }

    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const DrawnDial dial = drawnDialOf(knob);
    QVERIFY(dial.radius > 20.0);
    knob.setValue(50.0);
    sendMouse(knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 90.0)); // 83.3: the step inside below it is 50
    QCOMPARE(knob.value(), 50.0);
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, 0.0)); // Not a half turn in one move (#175: ambiguous)
    QCOMPARE(knob.value(), 50.0);
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, -90.0)); // 16.7: nearest step 25
    QCOMPARE(knob.value(), 25.0);
    sendMouse(knob, QEvent::MouseMove, dialPoint(dial, -120.0)); // 5.6: the nearest step inside is 25
    QCOMPARE(knob.value(), 25.0);
    sendMouse(knob, QEvent::MouseButtonRelease, dialPoint(dial, -120.0));
}

void tst_IndustrialKnob::limitsAreHatchedWithStopMarks_data()
{
    QTest::addColumn<bool>("discrete");
    QTest::addColumn<double>("low");
    QTest::addColumn<double>("high");
    QTest::newRow("continuous, 20-80") << false << 20.0 << 80.0;
    QTest::newRow("continuous, high only (0-70)") << false << 0.0 << 70.0;
    QTest::newRow("continuous, low only (35-100)") << false << 35.0 << 100.0;
    QTest::newRow("discrete, 10-60") << true << 10.0 << 60.0;
}

// #182: the parts of the scale outside the limits are hatched (lines, not a fill) in the band of the ticks, and each
// limit inside the range has a radial stop mark that reaches further in than the ticks. Nothing is drawn inside the
// limits, and limits equal to the range, or cleared, draw nothing
void tst_IndustrialKnob::limitsAreHatchedWithStopMarks()
{
    QFETCH(bool, discrete);
    QFETCH(double, low);
    QFETCH(double, high);

    IndustrialKnob knob;
    knob.setRange(0.0, 100.0);
    if (discrete) {
        knob.setMode(IndustrialKnob::KnobMode::Discrete);
        knob.setDiscreteSteps(5);
    }
    knob.setValue(50.0);
    knob.setTrackVisible(false);
    knob.setValueDisplayVisible(false);
    knob.resize(220, 240);
    knob.show();
    QVERIFY(QTest::qWaitForWindowExposed(&knob));
    const qreal dpr = knob.devicePixelRatioF();
    const internal::KnobScaleGeometry g = drawnGeometryOf(knob, knob.width(), knob.height());
    const QPointF center(g.centerX, g.centerY);
    const double tickLen = g.radius * 0.12; // As renderStaticScale()

    const QImage plain = renderKnob(knob);
    knob.setValueLimits(0.0, 100.0);
    QCOMPARE(renderKnob(knob), plain);
    knob.setValueLimits(low, high);
    const QImage limited = renderKnob(knob);

    const double lowAngle = angleOfValue(knob, low);
    const double highAngle = angleOfValue(knob, high);
    struct Count { int hatch{0}; int band{0}; int stop{0}; };
    Count below;
    Count above;
    for (int y = 0; y < plain.height(); ++y) {
        for (int x = 0; x < plain.width(); ++x) {
            const QPoint p(x, y);
            const double r = distanceOf(p, center, dpr);
            double a = angleOf(p, center, dpr);
            if (a - knob.startAngle() < 0.0) {
                a += 360.0;
            }
            const bool differs = plain.pixel(p) != limited.pixel(p);
            const double margin = 2.5 / r * 180.0 / M_PI; // 2.5 px across, in degrees
            const bool inBand = r >= g.scaleRadius - tickLen + 1.0 && r <= g.scaleRadius - 1.0;
            const bool onScale = a >= knob.startAngle() && a <= knob.startAngle() + knob.spanAngle();
            if (inBand && onScale && a < lowAngle - margin) {
                ++below.band;
                below.hatch += differs ? 1 : 0;
            }
            if (inBand && onScale && a > highAngle + margin) {
                ++above.band;
                above.hatch += differs ? 1 : 0;
            }
            if (!differs) {
                continue;
            }
            QVERIFY2(r >= g.scaleRadius - 1.5 * tickLen - 1.5 && r <= g.scaleRadius + 1.5,
                     qPrintable(QStringLiteral("pixel (%1, %2) at radius %3, outside the band %4-%5")
                                    .arg(x).arg(y).arg(r).arg(g.scaleRadius - 1.5 * tickLen).arg(g.scaleRadius)));
            QVERIFY2(a <= lowAngle + margin || a >= highAngle - margin,
                     qPrintable(QStringLiteral("pixel (%1, %2) at %3 degrees, inside the limits %4-%5")
                                    .arg(x).arg(y).arg(a).arg(lowAngle).arg(highAngle)));
            if (r < g.scaleRadius - 1.1 * tickLen) {
                (std::abs(a - lowAngle) <= margin ? below : above).stop += std::abs(a - lowAngle) <= margin
                                                                              || std::abs(a - highAngle) <= margin ? 1 : 0;
            }
        }
    }
    const int area = static_cast<int>(std::round(dpr * dpr));
    const auto checkSide = [&](const char *side, const Count &c, bool limited) {
        if (!limited) {
            QVERIFY2(c.hatch == 0 && c.stop == 0, qPrintable(QStringLiteral("%1: drawn without a limit").arg(QLatin1String(side))));
            return;
        }
        QVERIFY2(c.band > 0, side);
        const double fraction = static_cast<double>(c.hatch) / c.band;
        QVERIFY2(c.hatch >= 30 * area && fraction >= 0.1 && fraction <= 0.8,
                 qPrintable(QStringLiteral("%1: %2 of %3 band pixels hatched (%4)").arg(QLatin1String(side)).arg(c.hatch).arg(c.band).arg(fraction)));
        QVERIFY2(c.stop >= 4 * area, qPrintable(QStringLiteral("%1: %2 pixels of the stop mark").arg(QLatin1String(side)).arg(c.stop)));
    };
    checkSide("below the low limit", below, low > knob.minimum());
    checkSide("above the high limit", above, high < knob.maximum());

    knob.clearValueLimits();
    QCOMPARE(renderKnob(knob), plain);
}

// #182: the wheel is off by default: a wheel event changes nothing and is ignored, so it goes to the parent
void tst_IndustrialKnob::wheelIsOffByDefault()
{
    QWidget window;
    auto *knob = new IndustrialKnob(&window);
    knob->setRange(0.0, 100.0);
    knob->setValue(50.0);
    knob->resize(220, 240);
    QVERIFY(!knob->isWheelEnabled());
    QVERIFY(focusOn(*knob));
    QSignalSpy changed(knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(knob, &IndustrialKnob::valueCommitted);
    QVERIFY(!sendWheel(*knob, 120));
    QVERIFY(!sendWheel(*knob, -120));
    QCOMPARE(knob->value(), 50.0);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(committed.count(), 0);
}

// #182: with the wheel on, it acts only while the knob has focus; each notch (120 units, summed over smaller
// events) is one step, committed at once. What is left of a notch is dropped at focus out. The limits hold
void tst_IndustrialKnob::wheelStepsOnlyWithFocus()
{
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    auto *knob = new IndustrialKnob(&window);
    auto *other = new QLineEdit(&window);
    layout->addWidget(knob);
    layout->addWidget(other);
    knob->setRange(0.0, 100.0);
    knob->setStep(1.0);
    knob->setValue(50.0);
    QSignalSpy appearance(knob, &IndustrialKnob::appearanceChanged);
    knob->setWheelEnabled(true);
    knob->setWheelEnabled(true);
    QVERIFY(knob->isWheelEnabled());
    QCOMPARE(appearance.count(), 1);

    QSignalSpy changed(knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(knob, &IndustrialKnob::valueCommitted);
    QVERIFY(focusOn(*other));
    QVERIFY(!sendWheel(*knob, 120));
    QCOMPARE(knob->value(), 50.0);
    QCOMPARE(changed.count(), 0);

    QVERIFY(focusOn(*knob));
    QVERIFY(sendWheel(*knob, 120));
    QCOMPARE(knob->value(), 51.0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committed.last().at(0).toDouble(), 51.0);
    QVERIFY(sendWheel(*knob, -240)); // Two notches: two steps, two commits
    QCOMPARE(knob->value(), 49.0);
    QCOMPARE(committed.count(), 3);
    QCOMPARE(committed.at(1).at(0).toDouble(), 50.0);
    QCOMPARE(committed.at(2).at(0).toDouble(), 49.0);

    QVERIFY(sendWheel(*knob, 60)); // Half a notch, then the other half
    QCOMPARE(knob->value(), 49.0);
    QCOMPARE(committed.count(), 3);
    QVERIFY(sendWheel(*knob, 60));
    QCOMPARE(knob->value(), 50.0);
    QCOMPARE(committed.count(), 4);
    QVERIFY(sendWheel(*knob, 60)); // Half a notch, then back
    QVERIFY(sendWheel(*knob, -60));
    QCOMPARE(knob->value(), 50.0);
    QCOMPARE(committed.count(), 4);

    QVERIFY(sendWheel(*knob, 80)); // Dropped at focus out
    QVERIFY(focusOn(*other));
    QVERIFY(focusOn(*knob));
    QVERIFY(sendWheel(*knob, 80));
    QCOMPARE(knob->value(), 50.0);
    QVERIFY(sendWheel(*knob, 40));
    QCOMPARE(knob->value(), 51.0);
    QCOMPARE(committed.count(), 5);

    knob->setValueLimits(0.0, 52.0);
    QVERIFY(sendWheel(*knob, 360));
    QCOMPARE(knob->value(), 52.0);
    QCOMPARE(committed.count(), 6);
    QCOMPARE(committed.last().at(0).toDouble(), 52.0);
}

// #182: a part of a notch is kept with its sign until a whole notch is reached, down as up: half a notch down does
// not step (the notches are counted towards zero)
void tst_IndustrialKnob::wheelCountsHalfNotchesTowardsZero()
{
    QWidget window;
    auto *knob = new IndustrialKnob(&window);
    knob->setRange(0.0, 100.0);
    knob->setStep(1.0);
    knob->setValue(50.0);
    knob->setWheelEnabled(true);
    knob->resize(220, 240);
    QVERIFY(focusOn(*knob));
    QSignalSpy committed(knob, &IndustrialKnob::valueCommitted);
    QVERIFY(sendWheel(*knob, -60));
    QCOMPARE(knob->value(), 50.0);
    QVERIFY(sendWheel(*knob, -60));
    QCOMPARE(knob->value(), 49.0);
    QVERIFY(sendWheel(*knob, -90));
    QVERIFY(sendWheel(*knob, 60));
    QCOMPARE(knob->value(), 49.0); // -30 left
    QVERIFY(sendWheel(*knob, -90));
    QCOMPARE(knob->value(), 48.0);
    QCOMPARE(committed.count(), 2);
}

void tst_IndustrialKnob::wheelEndsTheRunningAction_data()
{
    QTest::addColumn<bool>("drag");
    QTest::newRow("drag") << true;
    QTest::newRow("held key") << false;
}

// #182: a wheel notch during a drag or a held key ends that action first (its commit), then steps and commits on its
// own; the release that follows commits nothing and the drag no longer moves the value
void tst_IndustrialKnob::wheelEndsTheRunningAction()
{
    QFETCH(bool, drag);
    QWidget window;
    auto *knob = new IndustrialKnob(&window);
    knob->setRange(0.0, 100.0);
    knob->setStep(1.0);
    knob->setWheelEnabled(true);
    knob->resize(220, 240);
    QVERIFY(focusOn(*knob));
    const DrawnDial dial = drawnDialOf(*knob);
    QVERIFY(dial.radius > 20.0);
    knob->setValue(50.0);
    QSignalSpy committed(knob, &IndustrialKnob::valueCommitted);
    if (drag) {
        sendMouse(*knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
        sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 45.0));
    } else {
        sendKey(*knob, QEvent::KeyPress, Qt::Key_PageUp, false);
    }
    const double reached = knob->value();
    QVERIFY(reached > 50.0);
    QCOMPARE(committed.count(), 0);
    QVERIFY(sendWheel(*knob, 120));
    QCOMPARE(committed.count(), 2);
    QCOMPARE(committed.at(0).at(0).toDouble(), reached);
    QCOMPARE(committed.at(1).at(0).toDouble(), knob->value());
    const double after = knob->value();
    QVERIFY(after > reached);
    if (drag) {
        sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 90.0));
        sendMouse(*knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    } else {
        sendKey(*knob, QEvent::KeyRelease, Qt::Key_PageUp, false);
    }
    QCOMPARE(knob->value(), after);
    QCOMPARE(committed.count(), 2);
}

void tst_IndustrialKnob::focusRingIsASolidRingInTextColor_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("height");
    QTest::newRow("220x240") << 220 << 240;
    QTest::newRow("160x180") << 160 << 180;
}

// #183: with the focus the knob draws a solid ring in textColor() around the grip, 4 px out from it, in the gap before
// the band of the ticks: every pixel the pen covers in full is in textColor() (not dashed, not translucent), all
// around, and nothing else changes
void tst_IndustrialKnob::focusRingIsASolidRingInTextColor()
{
    QFETCH(int, width);
    QFETCH(int, height);

    QWidget window;
    // A dark background, far from the default textColor, as in the dark theme: on the light default background of
    // the window a gap or a translucent ring would look like textColor
    QPalette palette = window.palette();
    palette.setColor(QPalette::Window, QColor(30, 33, 40));
    window.setPalette(palette);
    window.setAutoFillBackground(true);
    auto *knob = new IndustrialKnob(&window);
    auto *other = new QLineEdit(&window);
    knob->setRange(0.0, 100.0);
    knob->setValue(30.0);
    knob->setGeometry(0, 0, width, height);
    other->setGeometry(0, height + 10, width, 30);
    window.resize(width, height + 50);
    QVERIFY(focusOn(*other));
    const QImage plain = renderKnob(*knob);
    QVERIFY(focusOn(*knob));
    const QImage focused = renderKnob(*knob);

    const qreal dpr = knob->devicePixelRatioF();
    const internal::KnobScaleGeometry g = drawnGeometryOf(*knob, width, height);
    const QPointF center(g.centerX, g.centerY);
    const double grip = g.radius * 0.65;  // The knob, as paintEvent() draws it
    const double band = g.radius * 0.80;  // Inner end of the ticks: scaleRadius - tickLen
    const QVector<QPoint> changed = differingPixels(plain, focused);
    QVERIFY2(!changed.isEmpty(), "no focus indicator");
    for (const QPoint &p : changed) {
        const double r = distanceOf(p, center, dpr);
        QVERIFY2(r > grip + 0.5 && r < band - 0.5,
                 qPrintable(QStringLiteral("pixel (%1, %2) at radius %3, outside the gap %4-%5")
                                .arg(p.x()).arg(p.y()).arg(r).arg(grip).arg(band)));
    }
    // The pixels covered in full by the 2 px pen: the whole square of the pixel inside the annulus of the pen, from
    // ring - 1 to ring + 1 (its farthest corner within the outer edge, its nearest point outside the inner edge). They
    // must be in textColor; a pixel only partly covered mixes with the background, whatever the platform (#213)
    const double ring = grip + 4.0;
    const auto coveredInFull = [&](const QPoint &p) {
        const double left = p.x() / dpr - center.x();
        const double right = (p.x() + 1) / dpr - center.x();
        const double top = p.y() / dpr - center.y();
        const double bottom = (p.y() + 1) / dpr - center.y();
        const double farX = std::max(std::abs(left), std::abs(right));
        const double farY = std::max(std::abs(top), std::abs(bottom));
        const double nearX = (left <= 0.0 && right >= 0.0) ? 0.0 : std::min(std::abs(left), std::abs(right));
        const double nearY = (top <= 0.0 && bottom >= 0.0) ? 0.0 : std::min(std::abs(top), std::abs(bottom));
        return std::hypot(farX, farY) <= ring + 1.0 && std::hypot(nearX, nearY) >= ring - 1.0;
    };
    std::array<int, 72> perSector{}; // Pixels checked in each 5 degree sector
    int checked = 0;
    int off = 0;
    QString first;
    for (int y = 0; y < focused.height(); ++y) {
        for (int x = 0; x < focused.width(); ++x) {
            const QPoint p(x, y);
            if (!coveredInFull(p)) {
                continue;
            }
            // Without focus the ring is not there: what is under it must be far from textColor, or this test sees
            // nothing
            QVERIFY2(colourDistance(plain.pixel(p), knob->textColor()) > 200,
                     qPrintable(QStringLiteral("at (%1, %2) the background is too close to textColor").arg(x).arg(y)));
            ++checked;
            const double angle = std::fmod(angleOf(p, center, dpr) + 360.0, 360.0);
            ++perSector[std::min(71, static_cast<int>(angle / 5.0))];
            if (colourDistance(focused.pixel(p), knob->textColor()) > 48) {
                if (off++ == 0) {
                    const QRgb c = focused.pixel(p);
                    first = QStringLiteral("%1 degrees: rgb(%2, %3, %4)").arg(angle).arg(qRed(c)).arg(qGreen(c)).arg(qBlue(c));
                }
            }
        }
    }
    for (int i = 0; i < 72; ++i) {
        QVERIFY2(perSector[i] > 0, qPrintable(QStringLiteral("no pixel checked between %1 and %2 degrees").arg(i * 5).arg(i * 5 + 5)));
    }
    QVERIFY2(off == 0, qPrintable(QStringLiteral("%1 of %2 pixels of the ring are not textColor, the first at %3")
                                      .arg(off).arg(checked).arg(first)));
}

void tst_IndustrialKnob::focusTraversalReachesTheKnob_data()
{
    QTest::addColumn<bool>("readOnly");
    QTest::newRow("normal") << false;
    QTest::newRow("read-only") << true;
}

// #183: Tab and Shift+Tab bring the focus to the knob and take it away, also in read-only; a click gives it the focus;
// with the focus, the keys reach the knob through the real path (the focus widget of the window)
void tst_IndustrialKnob::focusTraversalReachesTheKnob()
{
    QFETCH(bool, readOnly);
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    auto *before = new QLineEdit(&window);
    auto *knob = new IndustrialKnob(&window);
    auto *after = new QLineEdit(&window);
    layout->addWidget(before);
    layout->addWidget(knob);
    layout->addWidget(after);
    knob->setRange(0.0, 100.0);
    knob->setValue(50.0);
    knob->setReadOnly(readOnly);
    knob->setMinimumSize(160, 180);
    QVERIFY(focusOn(*before));

    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
    QVERIFY2(knob->hasFocus(), "Tab did not reach the knob");
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
    QVERIFY2(after->hasFocus(), "Tab did not leave the knob");
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Backtab);
    QVERIFY2(knob->hasFocus(), "Shift+Tab did not reach the knob");
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Backtab);
    QVERIFY2(before->hasFocus(), "Shift+Tab did not leave the knob");

    QTest::mouseClick(knob, Qt::LeftButton, Qt::NoModifier, QPoint(knob->width() / 2, knob->height() / 2));
    QVERIFY2(knob->hasFocus(), "a click did not give the focus");
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Up);
    QCOMPARE(knob->value(), readOnly ? 50.0 : 51.0);
}

// #183: the accessible interface of the knob: role Dial, the name and description set by the application, the value
// text as the readout draws it (also with the display hidden), the value interface with value, range and step (in
// Discrete mode the step of a detent), and the read-only state
void tst_IndustrialKnob::accessibleInterfaceDescribesTheKnob()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 8000.0);
    knob.setPrecision(0);
    knob.setUnit(QStringLiteral("RPM"));
    knob.setStep(50.0);
    knob.setValue(2400.0);
    knob.setAccessibleName(QStringLiteral("Throttle"));
    knob.setAccessibleDescription(QStringLiteral("Target engine speed"));

    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(&knob);
    QVERIFY(iface);
    QCOMPARE(iface->role(), QAccessible::Dial);
    QCOMPARE(iface->text(QAccessible::Name), QStringLiteral("Throttle"));
    QCOMPARE(iface->text(QAccessible::Description), QStringLiteral("Target engine speed"));
    QCOMPARE(iface->text(QAccessible::Value), QStringLiteral("2400 RPM"));
    QAccessibleValueInterface *value = iface->valueInterface();
    QVERIFY(value);
    QCOMPARE(value->currentValue().toDouble(), 2400.0);
    QCOMPARE(value->minimumValue().toDouble(), 0.0);
    QCOMPARE(value->maximumValue().toDouble(), 8000.0);
    QCOMPARE(value->minimumStepSize().toDouble(), 50.0);
    QVERIFY(!iface->state().readOnly);

    knob.setValueDisplayVisible(false);
    knob.setValue(1234.0);
    QCOMPARE(iface->text(QAccessible::Value), QStringLiteral("1234 RPM"));
    QCOMPARE(value->currentValue().toDouble(), 1234.0);

    knob.setReadOnly(true);
    QVERIFY(iface->state().readOnly);
    knob.setReadOnly(false);
    QVERIFY(!iface->state().readOnly);

    knob.setRange(0.0, 100.0);
    knob.setMode(IndustrialKnob::KnobMode::Discrete);
    knob.setDiscreteSteps(5);
    knob.setValue(25.0);
    QCOMPARE(iface->text(QAccessible::Value), QStringLiteral("POS 2"));
    QCOMPARE(value->minimumStepSize().toDouble(), 25.0);
    QCOMPARE(value->maximumValue().toDouble(), 100.0);
}

// #183: without an accessible name the knob has none: the unit or anything else is not made into a name
void tst_IndustrialKnob::accessibleNameHasNoFallback()
{
    IndustrialKnob knob;
    knob.setUnit(QStringLiteral("bar"));
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(&knob);
    QVERIFY(iface);
    QCOMPARE(iface->role(), QAccessible::Dial);
    QCOMPARE(iface->text(QAccessible::Name), QString());
}

// #183: the knob is focusable, and focused while it has the focus
void tst_IndustrialKnob::accessibleFocusState()
{
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    auto *knob = new IndustrialKnob(&window);
    auto *other = new QLineEdit(&window);
    layout->addWidget(knob);
    layout->addWidget(other);
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(knob);
    QVERIFY(iface);
    QVERIFY(iface->state().focusable);
    QVERIFY(focusOn(*other));
    QVERIFY(!iface->state().focused);
    QVERIFY(focusOn(*knob));
    QVERIFY(iface->state().focused);
}

// #183: a value set by assistive technology is operator input: bound by the value limits, ignored in read-only, and
// committed (valueChanged() and valueCommitted()); a value that changes nothing, or that is not a finite number,
// commits nothing
void tst_IndustrialKnob::accessibleSetValueIsOperatorInput()
{
    IndustrialKnob knob;
    knob.setRange(0.0, 8000.0);
    knob.setValue(2400.0);
    QAccessibleValueInterface *value = QAccessible::queryAccessibleInterface(&knob)->valueInterface();
    QVERIFY(value);
    QSignalSpy changed(&knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(&knob, &IndustrialKnob::valueCommitted);

    value->setCurrentValue(3000.0);
    QCOMPARE(knob.value(), 3000.0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committed.last().at(0).toDouble(), 3000.0);

    value->setCurrentValue(3000.0);
    value->setCurrentValue(std::numeric_limits<double>::quiet_NaN());
    value->setCurrentValue(QStringLiteral("not a number"));
    QCOMPARE(knob.value(), 3000.0);
    QCOMPARE(committed.count(), 1);

    knob.setValueLimits(1000.0, 5000.0);
    value->setCurrentValue(7000.0);
    QCOMPARE(knob.value(), 5000.0);
    QCOMPARE(committed.count(), 2);
    QCOMPARE(committed.last().at(0).toDouble(), 5000.0);

    knob.setReadOnly(true);
    const int changes = changed.count();
    value->setCurrentValue(2000.0);
    QCOMPARE(knob.value(), 5000.0);
    QCOMPARE(changed.count(), changes);
    QCOMPARE(committed.count(), 2);
}

// #183: one value-change event at every change of the value, from every source (key, wheel, drag, assistive
// technology, setValue(), the clamping of setRange()), none when the value does not change; a range change sends one
// too; a state-change event when read-only changes
void tst_IndustrialKnob::accessibleEventsFollowTheValue()
{
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    auto *knob = new IndustrialKnob(&window);
    layout->addWidget(knob);
    knob->setRange(0.0, 100.0);
    knob->setStep(1.0);
    knob->setValue(50.0);
    knob->setMinimumSize(220, 240);
    knob->setWheelEnabled(true);
    QVERIFY(focusOn(*knob));
    const DrawnDial dial = drawnDialOf(*knob);
    QVERIFY(dial.radius > 20.0);

    AccessibleEvents events(*knob);
    using Ev = AccessibleEvents::Event;
    // The values of the events, which must all be value changes of the knob (-1 marks any other event)
    const auto values = [knob](const QList<Ev> &list) {
        QList<double> out;
        for (const Ev &e : list) {
            out.push_back(e.type == QAccessible::ValueChanged && e.object == knob ? e.value : -1.0);
        }
        return out;
    };

    knob->setValue(10.0);
    QCOMPARE(values(events.take()), QList<double>{10.0});
    knob->setValue(10.0);
    QCOMPARE(values(events.take()), QList<double>{});

    QTest::keyClick(knob, Qt::Key_Up);
    QCOMPARE(values(events.take()), QList<double>{11.0});
    QTest::keyClick(knob, Qt::Key_Home);
    QCOMPARE(values(events.take()), QList<double>{0.0});
    QTest::keyClick(knob, Qt::Key_Home); // Already there
    QCOMPARE(values(events.take()), QList<double>{});

    QVERIFY(sendWheel(*knob, 120));
    QCOMPARE(values(events.take()), QList<double>{1.0});

    knob->setValue(50.0);
    events.take();
    sendMouse(*knob, QEvent::MouseButtonPress, dialPoint(dial, 0.0));
    sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 45.0));
    sendMouse(*knob, QEvent::MouseMove, dialPoint(dial, 90.0));
    sendMouse(*knob, QEvent::MouseButtonRelease, dialPoint(dial, 90.0));
    const QList<double> dragged = values(events.take());
    QCOMPARE(dragged.size(), 2);
    QCOMPARE(dragged.last(), knob->value());

    QAccessible::queryAccessibleInterface(knob)->valueInterface()->setCurrentValue(40.0);
    QCOMPARE(values(events.take()), QList<double>{40.0});

    knob->setRange(0.0, 30.0); // Clamps the value
    QCOMPARE(values(events.take()), QList<double>{30.0});
    knob->setRange(0.0, 200.0); // Keeps the value; the range changed
    QCOMPARE(values(events.take()), QList<double>{30.0});

    knob->setReadOnly(true);
    const QList<Ev> state = events.take();
    QCOMPARE(state.size(), 1);
    QCOMPARE(state.first().type, QAccessible::StateChanged);
    QCOMPARE(state.first().object, static_cast<QObject *>(knob));
    QVERIFY(state.first().readOnly);
    knob->setReadOnly(true);
    QCOMPARE(events.take().size(), 0);
    knob->setReadOnly(false);
    QCOMPARE(events.take().size(), 1);
}

// #241: setValue() from the application during a drag is held: the pointer stays where the operator has it, the
// drag goes on from there, and the release commits the operator's value and drops the held one. Before, the pointer
// jumped to the value set and back at the next move
void tst_IndustrialKnob::setValueDuringADragIsHeld()
{
    ActionKnob k;
    QVERIFY(k.show());
    k.press(0.0);
    k.move(30.0);
    const double during = k.knob.value();
    QVERIFY(during > 55.0);
    QSignalSpy changed(&k.knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(&k.knob, &IndustrialKnob::valueCommitted);
    k.knob.setValue(10.0); // A value read back from the device
    QCOMPARE(k.knob.value(), during);
    QCOMPARE(changed.count(), 0);
    k.move(60.0);
    const double after = k.knob.value();
    ActionKnob reference; // The same drag with no setValue()
    QVERIFY(reference.show());
    reference.press(0.0);
    reference.move(30.0);
    reference.move(60.0);
    QVERIFY2(after == reference.knob.value(), qPrintable(QString::number(after, 'g', 17)));
    k.release(60.0);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committed.at(0).at(0).toDouble(), after);
    QCOMPARE(k.knob.value(), after);
    QCOMPARE(changed.count(), 1); // The move only: the held value is dropped after the commit
}

// #241: a read-back of the value the drag started from, between the last move and the release, no longer cancels
// the commit. Before, the release saw the start value again and committed nothing
void tst_IndustrialKnob::readBackBeforeTheReleaseKeepsTheCommit()
{
    ActionKnob k;
    QVERIFY(k.show());
    QSignalSpy committed(&k.knob, &IndustrialKnob::valueCommitted);
    k.press(0.0);
    k.move(30.0);
    const double during = k.knob.value();
    k.knob.setValue(50.0); // The device still reports the old value
    k.release(30.0);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committed.at(0).at(0).toDouble(), during);
    QCOMPARE(k.knob.value(), during);
}

// #241: the same for a held key: the next auto-repeat steps from the operator's value, not from the held one
void tst_IndustrialKnob::setValueDuringAHeldKeyIsHeld()
{
    ActionKnob k;
    QVERIFY(k.show());
    QSignalSpy committed(&k.knob, &IndustrialKnob::valueCommitted);
    sendKey(k.knob, QEvent::KeyPress, Qt::Key_Right, false);
    QCOMPARE(k.knob.value(), 51.0);
    k.knob.setValue(10.0);
    QCOMPARE(k.knob.value(), 51.0);
    sendKey(k.knob, QEvent::KeyPress, Qt::Key_Right, true);
    QCOMPARE(k.knob.value(), 52.0);
    sendKey(k.knob, QEvent::KeyRelease, Qt::Key_Right, false);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committed.at(0).at(0).toDouble(), 52.0);
    QCOMPARE(k.knob.value(), 52.0);
}

void tst_IndustrialKnob::heldValueAtTheEndOfTheAction_data()
{
    QTest::addColumn<int>("ending"); // 0 release, 1 focus out, 2 hide, 3 setReadOnly(true)
    QTest::addColumn<bool>("changed"); // Whether the action changed the value
    const char *names[] = {"release", "focus out", "hide", "read-only"};
    for (int ending = 0; ending < 4; ++ending) {
        QTest::newRow(qPrintable(QStringLiteral("%1, committed").arg(QLatin1String(names[ending])))) << ending << true;
        QTest::newRow(qPrintable(QStringLiteral("%1, unchanged").arg(QLatin1String(names[ending])))) << ending << false;
    }
}

// #241: however the action ends, the held value is dropped when the action commits, and applied (valueChanged(), no
// commit) when the action left the value where it started: then the read-back is news from the device. #243:
// setReadOnly(true) never commits, so the held value is applied in both cases
void tst_IndustrialKnob::heldValueAtTheEndOfTheAction()
{
    QFETCH(int, ending);
    QFETCH(bool, changed);
    ActionKnob k;
    if (ending == 2) {
        k.knob.setFocusPolicy(Qt::NoFocus); // A focused knob that is hidden also loses the focus
    }
    QVERIFY(k.show());
    k.press(0.0);
    k.move(30.0);
    if (!changed) {
        k.move(0.0); // Back to where it started
        QCOMPARE(k.knob.value(), 50.0);
    }
    const double operatorValue = k.knob.value();
    k.knob.setValue(20.0);
    QSignalSpy valueSpy(&k.knob, &IndustrialKnob::valueChanged);
    QSignalSpy committed(&k.knob, &IndustrialKnob::valueCommitted);
    switch (ending) {
    case 0: k.release(changed ? 30.0 : 0.0); break;
    case 1: {
        QFocusEvent focusOut(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
        QCoreApplication::sendEvent(&k.knob, &focusOut);
        break;
    }
    case 2: QVERIFY(ActionTest::hideWithoutFocus(k.knob)); break;
    default: k.knob.setReadOnly(true); break;
    }
    if (changed && ending != 3) {
        QCOMPARE(committed.count(), 1);
        QCOMPARE(committed.at(0).at(0).toDouble(), operatorValue);
        QCOMPARE(valueSpy.count(), 0);
        QCOMPARE(k.knob.value(), operatorValue);
    } else {
        QCOMPARE(committed.count(), 0);
        QCOMPARE(valueSpy.count(), 1);
        QCOMPARE(valueSpy.at(0).at(0).toDouble(), 20.0);
        QCOMPARE(k.knob.value(), 20.0);
    }
}

// #241: the latest call wins; a NaN is rejected with its warning and leaves the held value as it was
void tst_IndustrialKnob::latestHeldValueWinsAndNaNKeepsIt()
{
    ActionKnob k;
    QVERIFY(k.show());
    k.press(0.0);
    k.knob.setValue(20.0);
    k.knob.setValue(30.0);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("non-finite")));
    k.knob.setValue(std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(k.knob.value(), 50.0);
    k.release(0.0); // The press alone changed nothing
    QCOMPARE(k.knob.value(), 30.0);
}

// #241: setRange() during a drag is applied at once and clamps the operator's value; the drag goes on from the
// clamped value, on the new scale. Before, the next move took the angle of the drag on the old scale
void tst_IndustrialKnob::setRangeDuringADragClampsAndTheDragGoesOn()
{
    ActionKnob k;
    QVERIFY(k.show());
    k.press(0.0);
    k.move(30.0);
    QVERIFY(k.knob.value() > 60.0);
    QSignalSpy changed(&k.knob, &IndustrialKnob::valueChanged);
    k.knob.setRange(0.0, 60.0);
    QCOMPARE(k.knob.value(), 60.0);
    QCOMPARE(changed.count(), 1);
    k.move(0.0); // Back by the same turn of the pointer, on the scale 0-60
    // The reference: a drag that starts at 60 on the scale 0-60, with the pointer where the first one last was
    ActionKnob reference;
    QVERIFY(reference.show());
    reference.knob.setRange(0.0, 60.0);
    reference.knob.setValue(60.0);
    reference.press(30.0);
    reference.move(0.0);
    QVERIFY(reference.knob.value() < 55.0);
    QVERIFY2(k.knob.value() == reference.knob.value(),
             qPrintable(QStringLiteral("%1, reference %2").arg(k.knob.value(), 0, 'g', 17).arg(reference.knob.value(), 0, 'g', 17)));
}

// #204 item 10: the drag goes on from \a k's value after a configuration change in the middle of it. \a k has been
// dragged to \a lastAngle; the reference is a knob configured by \a configure, at the value \a k shows, pressed at
// \a lastAngle. Both move to \a nextAngle and must reach the same value
static void compareWithAReferenceDrag(ActionKnob &k, const std::function<void(IndustrialKnob &)> &configure,
                                      double lastAngle, double nextAngle)
{
    const double shown = k.knob.value();
    k.move(nextAngle);
    ActionKnob reference;
    QVERIFY(reference.show());
    configure(reference.knob);
    reference.knob.setValue(shown);
    QCOMPARE(reference.knob.value(), shown);
    reference.press(lastAngle);
    reference.move(nextAngle);
    QVERIFY2(k.knob.value() == reference.knob.value(),
             qPrintable(QStringLiteral("from %1: %2, reference %3").arg(shown).arg(k.knob.value(), 0, 'g', 17)
                            .arg(reference.knob.value(), 0, 'g', 17)));
}

// #204 item 10: setMode() during a drag snaps the value to a step, and the drag goes on from that step, as after
// setRange() (#241). Before, the next move went on from the angle of the value before the snap: from 61.1, snapped
// to 50, a further 10 degrees gave 75 instead of staying on 50
void tst_IndustrialKnob::setModeDuringADragGoesOnFromTheSnappedValue()
{
    ActionKnob k;
    QVERIFY(k.show());
    k.press(0.0);
    k.move(30.0);
    QVERIFY(k.knob.value() > 60.0 && k.knob.value() < 62.5);
    k.knob.setMode(IndustrialKnob::KnobMode::Discrete); // 5 steps: 0, 25, 50, 75, 100
    QCOMPARE(k.knob.value(), 50.0);
    compareWithAReferenceDrag(k, [](IndustrialKnob &r) { r.setMode(IndustrialKnob::KnobMode::Discrete); }, 30.0, 40.0);
}

// #204 item 10: setDiscreteSteps() during a drag in Discrete mode snaps the value to the new steps, and the drag goes
// on from there. Before, from 75 snapped to 100 by 3 steps, turning back 10 degrees gave 50 instead of staying on 100
void tst_IndustrialKnob::setDiscreteStepsDuringADragGoesOnFromTheSnappedValue()
{
    ActionKnob k;
    QVERIFY(k.show());
    k.knob.setMode(IndustrialKnob::KnobMode::Discrete); // 5 steps: 0, 25, 50, 75, 100
    k.press(0.0);
    k.move(45.0);
    QCOMPARE(k.knob.value(), 75.0);
    k.knob.setDiscreteSteps(3); // 0, 50, 100
    QCOMPARE(k.knob.value(), 100.0);
    compareWithAReferenceDrag(k, [](IndustrialKnob &r) {
        r.setMode(IndustrialKnob::KnobMode::Discrete);
        r.setDiscreteSteps(3);
    }, 45.0, 35.0);
}

// #241: a held value is clamped to the range in force when it is applied, not when it arrives
void tst_IndustrialKnob::heldValueIsClampedWhenApplied()
{
    ActionKnob k;
    QVERIFY(k.show());
    QSignalSpy committed(&k.knob, &IndustrialKnob::valueCommitted);
    k.press(0.0);
    k.knob.setValue(150.0); // Above the maximum of 100 when it arrives
    k.knob.setRange(0.0, 200.0);
    k.release(0.0);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(k.knob.value(), 150.0);
}

// #241: a held value sends no accessibility event, since nothing shown changed; applied at the end, it sends one
void tst_IndustrialKnob::heldValueSendsNoAccessibilityEventUntilApplied()
{
    ActionKnob k;
    QVERIFY(k.show());
    AccessibleEvents events(k.knob);
    k.press(0.0);
    k.knob.setValue(20.0);
    QCOMPARE(events.take().size(), 0);
    k.release(0.0);
    const QList<AccessibleEvents::Event> applied = events.take();
    QCOMPARE(applied.size(), 1);
    QCOMPARE(applied.at(0).type, QAccessible::ValueChanged);
    QCOMPARE(applied.at(0).value, 20.0);
}


// #241: operatorActiveChanged(true) before the first valueChanged() of the action, at the press (or the first key
// press, even when it changes nothing); at the end isOperatorActive() is already false in the slots, and
// operatorActiveChanged(false) comes after the commit or after the held value applied. The property follows
void tst_IndustrialKnob::operatorActiveSignalsInOrder()
{
    ActionKnob k;
    QVERIFY(k.show());
    k.knob.setStep(1.0);
    ActionLog log(k.knob);
    QVERIFY(!k.knob.isOperatorActive());
    sendKey(k.knob, QEvent::KeyPress, Qt::Key_Right, false);
    QVERIFY(k.knob.isOperatorActive());
    QCOMPARE(k.knob.property("operatorActive").toBool(), true);
    sendKey(k.knob, QEvent::KeyPress, Qt::Key_Right, true);
    sendKey(k.knob, QEvent::KeyRelease, Qt::Key_Right, false);
    QCOMPARE(log.take(), QStringLiteral("active true (on); changed 51 (on); changed 52 (on); committed 52 (off); "
                                        "active false (off)"));
    QCOMPARE(k.knob.property("operatorActive").toBool(), false);

    // A drag back to its start, with a value held: applied after the end, before operatorActiveChanged(false)
    k.press(0.0);
    QCOMPARE(log.take(), QStringLiteral("active true (on)"));
    k.knob.setValue(20.0);
    k.release(0.0);
    QCOMPARE(log.take(), QStringLiteral("changed 20 (off); active false (off)"));

    // A key at the end that changes nothing is still an action
    sendKey(k.knob, QEvent::KeyPress, Qt::Key_Home, false);
    sendKey(k.knob, QEvent::KeyRelease, Qt::Key_Home, false);
    sendKey(k.knob, QEvent::KeyPress, Qt::Key_Home, false);
    sendKey(k.knob, QEvent::KeyRelease, Qt::Key_Home, false);
    QCOMPARE(log.take(), QStringLiteral("active true (on); changed 0 (on); committed 0 (off); active false (off); "
                                        "active true (on); active false (off)"));
}

// #241: a slot of valueCommitted() that writes the value and sets what the device reports sees the knob idle: its
// setValue() is applied at once
void tst_IndustrialKnob::setValueFromTheCommitSlotIsApplied()
{
    ActionKnob k;
    QVERIFY(k.show());
    ActionLog log(k.knob); // Connected first, so that it logs the commit before what the slot does
    QObject::connect(&k.knob, &IndustrialKnob::valueCommitted, &k.knob, [&k] { k.knob.setValue(40.0); });
    sendKey(k.knob, QEvent::KeyPress, Qt::Key_Right, false);
    sendKey(k.knob, QEvent::KeyRelease, Qt::Key_Right, false);
    QCOMPARE(k.knob.value(), 40.0);
    QCOMPARE(log.take(), QStringLiteral("active true (on); changed 51 (on); committed 51 (off); changed 40 (off); "
                                        "active false (off)"));
}

// #241: a wheel notch and a value set by assistive technology are applied and committed at once: no action, and an
// action running ends first, with its commit
void tst_IndustrialKnob::wheelAndAssistiveTechnologyAreNotActions()
{
    ActionKnob k;
    k.knob.setWheelEnabled(true);
    QVERIFY(k.show());
    QVERIFY(focusOn(k.knob));
    ActionLog log(k.knob);
    QVERIFY(sendWheel(k.knob, 120));
    QCOMPARE(log.take(), QStringLiteral("changed 51 (off); committed 51 (off)"));
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(&k.knob);
    QVERIFY(iface && iface->valueInterface());
    iface->valueInterface()->setCurrentValue(40.0);
    QCOMPARE(log.take(), QStringLiteral("changed 40 (off); committed 40 (off)"));

    sendKey(k.knob, QEvent::KeyPress, Qt::Key_Right, false); // 41, the key held
    iface->valueInterface()->setCurrentValue(60.0);
    QVERIFY(!k.knob.isOperatorActive());
    QCOMPARE(log.take(), QStringLiteral("active true (on); changed 41 (on); committed 41 (off); active false (off); "
                                        "changed 60 (off); committed 60 (off)"));
}

#include "tst_IndustrialKnob.moc"


