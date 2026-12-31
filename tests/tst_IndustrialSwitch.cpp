// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtTest/QtTest>
#include <QtIndustrialWidgets/IndustrialSwitch.h>

#include "AccessibleEventLog.h"
#include "FontDpiTestUtils.h"
#include "FontTestUtils.h"
#include "internal/IndustrialSwitchLayout.h"
#include "internal/IndustrialSwitchTestAccess.h"
#include "ActionTestUtils.h"
#include <QtGui/QAccessible>
#include <QtGui/QImage>
#include <QtGui/QPixmap>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

using namespace QtIndustrialWidgets;

namespace {

// #44: the switch configurations of the gallery sizes
struct SwitchConfig {
    IndustrialSwitch::SwitchType type{IndustrialSwitch::SwitchType::ToggleLever};
    Qt::Orientation orientation{Qt::Vertical};
    QSize size;
    int positions{2};
    int sizeMode{0}; // 0: size, 1: sizeHint() of the guarded switch, 2: its minimumSizeHint()
};

struct SwitchTexts {
    QString title = QStringLiteral("EMERGENCY");
    QString on = QStringLiteral("ARMED");
    QString off = QStringLiteral("SAFE");
    QString center = QStringLiteral("AUTO");
};

std::unique_ptr<IndustrialSwitch> makeSwitch(const SwitchConfig &c, bool guard, bool open, const SwitchTexts &t = {})
{
    auto sw = std::make_unique<IndustrialSwitch>();
    sw->setAnimated(false);
    sw->setSwitchType(c.type);
    sw->setOrientation(c.orientation);
    sw->setPositionCount(c.positions);
    sw->setHasLed(true);
    sw->setHasSafetyGuard(guard);
    if (guard) {
        sw->setGuardOpen(open);
    }
    sw->setLabel(t.title);
    sw->setLabelOn(t.on);
    sw->setLabelOff(t.off);
    sw->setLabelCenter(c.positions == 3 ? t.center : QString());
    sw->setChecked(true); // LED lit, with its glow
    if (c.sizeMode != 0) {
        // the size hint, or the minimum size hint, of the same switch with a guard
        auto guarded = makeSwitch(SwitchConfig{c.type, c.orientation, QSize(100, 100), c.positions}, true, false, t);
        sw->resize(c.sizeMode == 1 ? guarded->sizeHint() : guarded->minimumSizeHint());
    } else {
        sw->resize(c.size);
    }
    return sw;
}

// #44: from minimumSizeHint() up, no label is clipped or covered; below it, only "no label covered"
// is guaranteed. The tests decide per switch by comparing with its minimumSizeHint().
bool atLeastMinimum(const IndustrialSwitch &sw)
{
    const QSize min = sw.minimumSizeHint();
    return sw.width() >= min.width() && sw.height() >= min.height();
}

void noteReducedCriterion(const IndustrialSwitch &sw)
{
    const QSize min = sw.minimumSizeHint();
    qInfo("%dx%d is below minimumSizeHint() %dx%d: only \"no label covered\" applies", sw.width(), sw.height(), min.width(), min.height());
}

// The switch rendered at the screen device pixel ratio (QT_SCALE_FACTOR in ctest)
QImage grabImage(IndustrialSwitch &sw)
{
    return sw.grab().toImage().convertToFormat(QImage::Format_ARGB32);
}

// Device pixels that differ between two renders of the same size, sorted
std::vector<QPoint> differingPixels(const QImage &a, const QImage &b)
{
    std::vector<QPoint> out;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            if (a.pixel(x, y) != b.pixel(x, y)) {
                out.push_back(QPoint(x, y));
            }
        }
    }
    return out;
}

int commonPixels(const std::vector<QPoint> &a, const std::vector<QPoint> &b)
{
    auto less = [](const QPoint &p, const QPoint &q) { return p.y() != q.y() ? p.y() < q.y() : p.x() < q.x(); };
    int n = 0;
    for (const QPoint &p : a) {
        n += std::binary_search(b.begin(), b.end(), p, less) ? 1 : 0;
    }
    return n;
}

// The pixels of one element are isolated by changing only its public colour: the layout does not
// change between the two renders (#44: labels move with the guard and the switch size depends on
// the texts, so renders with and without labels or guard cannot be compared pixel by pixel).
std::vector<QPoint> textInk(IndustrialSwitch &sw)
{
    const QColor original = sw.textColor();
    sw.setTextColor(Qt::white);
    const QImage a = grabImage(sw);
    sw.setTextColor(Qt::red);
    const QImage b = grabImage(sw);
    sw.setTextColor(original);
    return differingPixels(a, b);
}

std::vector<QPoint> guardPixels(IndustrialSwitch &sw)
{
    const QColor original = sw.guardColor();
    const QImage a = grabImage(sw);
    sw.setGuardColor(Qt::blue);
    const QImage b = grabImage(sw);
    sw.setGuardColor(original);
    return differingPixels(a, b);
}

std::vector<QPoint> ledPixels(IndustrialSwitch &sw)
{
    const QColor original = sw.ledColor();
    const QImage a = grabImage(sw);
    sw.setLedColor(Qt::blue);
    const QImage b = grabImage(sw);
    sw.setLedColor(original);
    return differingPixels(a, b);
}

QRect boundingBox(const std::vector<QPoint> &pixels)
{
    QRect box;
    for (const QPoint &p : pixels) {
        box |= QRect(p, QSize(1, 1));
    }
    return box;
}

double linearChannel(int c)
{
    const double v = c / 255.0;
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

// WCAG 2.x relative luminance
double luminance(QRgb p)
{
    return 0.2126 * linearChannel(qRed(p)) + 0.7152 * linearChannel(qGreen(p)) + 0.0722 * linearChannel(qBlue(p));
}

void addSwitchRows()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<int>("orientation");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("positions");
    QTest::addColumn<int>("sizeMode");
    using T = IndustrialSwitch::SwitchType;
    for (T type : {T::ToggleLever, T::Rocker}) {
        for (int positions : {2, 3}) {
            for (const QSize &size : {QSize(120, 190), QSize(180, 220)}) {
                QTest::addRow("%s V %dx%d %d-pos", type == T::Rocker ? "rocker" : "toggle", size.width(), size.height(), positions)
                    << static_cast<int>(type) << static_cast<int>(Qt::Vertical) << size << positions << 0;
            }
            for (const QSize &size : {QSize(180, 120), QSize(220, 120)}) {
                QTest::addRow("%s H %dx%d %d-pos", type == T::Rocker ? "rocker" : "toggle", size.width(), size.height(), positions)
                    << static_cast<int>(type) << static_cast<int>(Qt::Horizontal) << size << positions << 0;
            }
            // At minimumSizeHint() of the switch with a guard
            for (Qt::Orientation o : {Qt::Vertical, Qt::Horizontal}) {
                QTest::addRow("%s %s minimumSizeHint %d-pos", type == T::Rocker ? "rocker" : "toggle", o == Qt::Vertical ? "V" : "H", positions)
                    << static_cast<int>(type) << static_cast<int>(o) << QSize() << positions << 2;
            }
        }
        // At sizeHint() of the switch with a guard and 3 positions
        for (Qt::Orientation o : {Qt::Vertical, Qt::Horizontal}) {
            QTest::addRow("%s %s sizeHint 3-pos", type == T::Rocker ? "rocker" : "toggle", o == Qt::Vertical ? "V" : "H")
                << static_cast<int>(type) << static_cast<int>(o) << QSize() << 3 << 1;
        }
    }
}

// #183: distance between two axis-aligned rectangles, 0 when they meet
double rectDistance(const QRectF &a, const QRectF &b)
{
    const double dx = std::max({0.0, a.left() - b.right(), b.left() - a.right()});
    const double dy = std::max({0.0, a.top() - b.bottom(), b.top() - a.bottom()});
    return std::hypot(dx, dy);
}

// #183: a rounded rectangle as QPainter::drawRoundedRect() draws it, with circular corners: the rectangle shrunk by
// the radius, widened by a disc of that radius (a convex set)
struct RoundedRect {
    QRectF rect;
    double radius;
    QRectF core() const { return rect.adjusted(radius, radius, -radius, -radius); }
    bool contains(const QPointF &p) const { return rectDistance(QRectF(p, QSizeF(0, 0)), core()) <= radius; }
    bool containsAll(const QRectF &square) const
    {
        return contains(square.topLeft()) && contains(square.topRight()) && contains(square.bottomLeft())
            && contains(square.bottomRight());
    }
    bool meets(const QRectF &square) const { return rectDistance(square, core()) <= radius; }
    bool meetsInside(const QRectF &square) const { return rectDistance(square, core()) < radius; }
};

// #183: focus on \a widget in its active window
bool focusOn(QWidget &widget)
{
    QWidget *window = widget.window();
    if (!window->isVisible()) {
        window->show();
    }
    window->activateWindow();
    if (!QTest::qWaitForWindowActive(window)) {
        return false;
    }
    widget.setFocus(Qt::OtherFocusReason);
    return QTest::qWaitFor([&] { return widget.hasFocus(); });
}

// #183: the layout of \a sw, as paintEvent() computes it
internal::SwitchLayout layoutOf(const IndustrialSwitch &sw)
{
    internal::SwitchLayoutInput in;
    in.size = sw.size();
    in.orientation = sw.orientation();
    in.positions = sw.positionCount();
    in.guard = sw.hasSafetyGuard();
    in.font = sw.font();
    in.title = sw.label();
    in.on = sw.labelOn();
    in.off = sw.labelOff();
    in.center = sw.labelCenter();
    return internal::layoutSwitch(in);
}

// #183: the accessibility events of a switch, as text ("checked", "value 2", "readOnly", "name"), seen through the test
// hook: under QT_QPA_PLATFORM=offscreen there is no accessibility backend (AccessibleEventLog.h)
using AccessibleEvents = AccessibleEventLog<internal::IndustrialSwitchTestAccess, IndustrialSwitch>;

// #183: a wheel step sent to \a sw; true if the switch took it
bool sendWheel(IndustrialSwitch &sw, int delta)
{
    const QPointF pos(sw.width() / 2.0, sw.height() / 2.0);
    QWheelEvent wheel(pos, sw.mapToGlobal(pos), QPoint(), QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    wheel.setAccepted(false);
    QCoreApplication::sendEvent(&sw, &wheel);
    return wheel.isAccepted();
}

SwitchConfig fetchConfig()
{
    QFETCH(int, type);
    QFETCH(int, orientation);
    QFETCH(QSize, size);
    QFETCH(int, positions);
    QFETCH(int, sizeMode);
    return {static_cast<IndustrialSwitch::SwitchType>(type), static_cast<Qt::Orientation>(orientation), size, positions, sizeMode};
}

} // namespace

class tst_IndustrialSwitch : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void fontChangeRefreshesCache();
    void cacheTextsAtTheWidgetDpi_data();
    void cacheTextsAtTheWidgetDpi();
    void cacheTextsAfterADpiChange_data();
    void cacheTextsAfterADpiChange();
    void sizeHintsFollowADpiChange_data();
    void sizeHintsFollowADpiChange();
    void defaultValues();
    void twoPositionToggle();
    void threePositionSwitch();
    void safetyGuardBehavior();
    void switchStylesAndOrientations();
    void signalEmission();
    void keyboardInteraction();
    void closedGuardBlocksUserInput_data();
    void closedGuardBlocksUserInput();
    void renderOffscreen();
    void extremeResizeNoCrash();
    void ledDoesNotCoverLabels_data() { addSwitchRows(); }
    void ledDoesNotCoverLabels();
    void guardDoesNotCoverLabels_data() { addSwitchRows(); }
    void guardDoesNotCoverLabels();
    void guardStaysInsideWidget_data() { addSwitchRows(); }
    void guardStaysInsideWidget();
    void closedGuardLabelsReadable_data() { addSwitchRows(); }
    void closedGuardLabelsReadable();
    void labelsNotClipped_data() { addSwitchRows(); }
    void labelsNotClipped();
    void labelInkBeyondAdvanceStaysInPlate();
    void widerFontFullCriterionAtMinimumSize_data();
    void widerFontFullCriterionAtMinimumSize();
    void sizeHintKeepsGuardedThreePositionSwitchReadable_data();
    void sizeHintKeepsGuardedThreePositionSwitchReadable();
    void focusRingAlongThePlate_data() { addSwitchRows(); }
    void focusRingAlongThePlate();
    void focusTraversalReachesTheSwitch_data();
    void focusTraversalReachesTheSwitch();
    void accessibleTwoPositions();
    void accessibleThreePositions();
    void accessibleNameFallsBackToTheTitle();
    void accessibleClosedGuard_data();
    void accessibleClosedGuard();
    void accessibleEventsFollowThePosition_data();
    void accessibleEventsFollowThePosition();
    void positionCountChangeNotifiesThePosition_data();
    void positionCountChangeNotifiesThePosition();
    void positionCountChangeStopsTheLeverOnTheClampedPosition();
    // #243: disabled
    void disabledDrawsTheMarkOnADisc_data();
    void disabledDrawsTheMarkOnADisc();
    void disabledIgnoresTheOperatorInput();
    void disableStopsTheDrag_data();
    void disableStopsTheDrag();
};

void tst_IndustrialSwitch::defaultValues()
{
    IndustrialSwitch sw;
    QCOMPARE(sw.positionCount(), 2);
    QCOMPARE(sw.position(), 0);
    QCOMPARE(sw.isChecked(), false);
    QCOMPARE(sw.switchType(), IndustrialSwitch::SwitchType::ToggleLever);
    QCOMPARE(sw.hasSafetyGuard(), false);
}

void tst_IndustrialSwitch::twoPositionToggle()
{
    IndustrialSwitch sw;
    sw.setAnimated(false);

    sw.setChecked(true);
    QCOMPARE(sw.position(), 1);
    QCOMPARE(sw.isChecked(), true);

    sw.toggle();
    QCOMPARE(sw.position(), 0);
    QCOMPARE(sw.isChecked(), false);
}

void tst_IndustrialSwitch::threePositionSwitch()
{
    IndustrialSwitch sw;
    sw.setAnimated(false);
    sw.setPositionCount(3);

    QCOMPARE(sw.positionCount(), 3);
    sw.setPosition(2);
    QCOMPARE(sw.position(), 2);
    QCOMPARE(sw.isChecked(), true);

    sw.setPosition(1);
    QCOMPARE(sw.position(), 1);
    QCOMPARE(sw.isChecked(), false);
}

void tst_IndustrialSwitch::safetyGuardBehavior()
{
    IndustrialSwitch sw;
    sw.setAnimated(false);
    sw.setHasSafetyGuard(true);

    QCOMPARE(sw.hasSafetyGuard(), true);
    QCOMPARE(sw.isGuardOpen(), false);

    QSignalSpy guardSpy(&sw, &IndustrialSwitch::guardToggled);
    sw.setGuardOpen(true);

    QCOMPARE(guardSpy.count(), 1);
    QCOMPARE(sw.isGuardOpen(), true);

    sw.setGuardOpen(false);
    QCOMPARE(sw.isGuardOpen(), false);
}

void tst_IndustrialSwitch::switchStylesAndOrientations()
{
    IndustrialSwitch sw;
    sw.setSwitchType(IndustrialSwitch::SwitchType::Rocker);
    QCOMPARE(sw.switchType(), IndustrialSwitch::SwitchType::Rocker);

    sw.setOrientation(Qt::Horizontal);
    QCOMPARE(sw.orientation(), Qt::Horizontal);
}

void tst_IndustrialSwitch::signalEmission()
{
    IndustrialSwitch sw;
    sw.setAnimated(false);

    QSignalSpy posSpy(&sw, &IndustrialSwitch::positionChanged);
    QSignalSpy toggleSpy(&sw, &IndustrialSwitch::toggled);

    sw.setPosition(1);
    QCOMPARE(posSpy.count(), 1);
    QCOMPARE(toggleSpy.count(), 1);
}

void tst_IndustrialSwitch::keyboardInteraction()
{
    IndustrialSwitch sw;
    sw.setAnimated(false);

    QTest::keyClick(&sw, Qt::Key_Space);
    QCOMPARE(sw.position(), 1);

    QTest::keyClick(&sw, Qt::Key_Space);
    QCOMPARE(sw.position(), 0);
}

// #142: with the safety guard closed, no key, click, drag or wheel step changes the position; the only
// effect of user input is opening the guard (click, Space, Return), as docs/widgets.md says
void tst_IndustrialSwitch::closedGuardBlocksUserInput_data()
{
    QTest::addColumn<int>("orientation");
    QTest::addColumn<int>("positions");
    QTest::addColumn<int>("start");
    for (const Qt::Orientation o : {Qt::Vertical, Qt::Horizontal}) {
        const char *on = o == Qt::Vertical ? "vertical" : "horizontal";
        QTest::addRow("%s, 2 positions, at 0", on) << int(o) << 2 << 0;
        QTest::addRow("%s, 2 positions, at 1", on) << int(o) << 2 << 1;
        QTest::addRow("%s, 3 positions, at 1", on) << int(o) << 3 << 1;
    }
}

void tst_IndustrialSwitch::closedGuardBlocksUserInput()
{
    QFETCH(int, orientation);
    QFETCH(int, positions);
    QFETCH(int, start);
    const auto o = static_cast<Qt::Orientation>(orientation);

    IndustrialSwitch sw;
    sw.setAnimated(false);
    sw.setOrientation(o);
    sw.setPositionCount(positions);
    sw.resize(o == Qt::Vertical ? QSize(100, 160) : QSize(160, 100));
    sw.setHasSafetyGuard(true);

    // Puts the switch back at the start position with the guard closed
    const auto rearm = [&] {
        sw.setGuardOpen(false);
        sw.setPosition(start);
        QCOMPARE(sw.position(), start);
        QVERIFY(!sw.isGuardOpen());
    };

    // Keys: those that open the guard, and those that move an unguarded switch
    const QList<Qt::Key> openingKeys{Qt::Key_Space, Qt::Key_Return};
    const QList<Qt::Key> movingKeys{Qt::Key_Up, Qt::Key_Right, Qt::Key_Down, Qt::Key_Left};
    for (const Qt::Key key : openingKeys + movingKeys) {
        rearm();
        QSignalSpy posSpy(&sw, &IndustrialSwitch::positionChanged);
        QTest::keyClick(&sw, key);
        const QString what = QStringLiteral("key ") + QKeySequence(key).toString();
        QVERIFY2(sw.position() == start && posSpy.isEmpty(),
                 qPrintable(what + QStringLiteral(" moved the switch to %1 with the guard closed").arg(sw.position())));
        QVERIFY2(sw.isGuardOpen() == openingKeys.contains(key),
                 qPrintable(what + (sw.isGuardOpen() ? QStringLiteral(" opened") : QStringLiteral(" did not open"))
                            + QStringLiteral(" the guard")));
    }

    // Control: with the guard open, the same moving keys do move the switch when the move is possible,
    // so the keys above did reach the widget
    for (const Qt::Key key : movingKeys) {
        const bool up = key == Qt::Key_Up || key == Qt::Key_Right;
        if ((up && start == positions - 1) || (!up && start == 0)) {
            continue;
        }
        rearm();
        sw.setGuardOpen(true);
        QTest::keyClick(&sw, key);
        QCOMPARE(sw.position(), up ? start + 1 : start - 1);
    }

    // Clicks over the whole widget: each one may only open the guard
    const QRect r = sw.rect();
    const QList<QPoint> points{r.center(), QPoint(r.center().x(), r.top() + 8), QPoint(r.center().x(), r.bottom() - 8),
                               QPoint(r.left() + 8, r.center().y()), QPoint(r.right() - 8, r.center().y())};
    for (const QPoint &pt : points) {
        rearm();
        QSignalSpy posSpy(&sw, &IndustrialSwitch::positionChanged);
        QTest::mouseClick(&sw, Qt::LeftButton, Qt::NoModifier, pt);
        QVERIFY2(sw.position() == start && posSpy.isEmpty(),
                 qPrintable(QStringLiteral("a click at (%1, %2) moved the switch to %3 with the guard closed")
                                .arg(pt.x()).arg(pt.y()).arg(sw.position())));
        QVERIFY2(sw.isGuardOpen(), "a click did not open the guard");
    }

    // Drag across the switch with the guard closed (the press opens the guard; the drag must not move it)
    rearm();
    {
        QSignalSpy posSpy(&sw, &IndustrialSwitch::positionChanged);
        const QPoint from = o == Qt::Vertical ? QPoint(r.center().x(), r.bottom() - 8) : QPoint(r.left() + 8, r.center().y());
        const QPoint to = o == Qt::Vertical ? QPoint(r.center().x(), r.top() + 8) : QPoint(r.right() - 8, r.center().y());
        QTest::mousePress(&sw, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(&sw, to);
        QTest::mouseRelease(&sw, Qt::LeftButton, Qt::NoModifier, to);
        QVERIFY2(sw.position() == start && posSpy.isEmpty(), "a drag moved the switch with the guard closed");
    }

    // Wheel steps in both directions
    for (const int delta : {120, -120}) {
        rearm();
        QSignalSpy posSpy(&sw, &IndustrialSwitch::positionChanged);
        QWheelEvent wheel(QPointF(r.center()), sw.mapToGlobal(QPointF(r.center())), QPoint(), QPoint(0, delta),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&sw, &wheel);
        QVERIFY2(sw.position() == start && posSpy.isEmpty(),
                 qPrintable(QStringLiteral("a wheel step of %1 moved the switch with the guard closed").arg(delta)));
        QVERIFY(!sw.isGuardOpen());
    }
}

void tst_IndustrialSwitch::renderOffscreen()
{
    IndustrialSwitch sw;
    sw.setLabel(QStringLiteral("TEST"));
    sw.setHasSafetyGuard(true);
    sw.setChecked(true);
    sw.resize(80, 130);

    QPixmap pix(sw.size());
    sw.render(&pix);
    QVERIFY(!pix.isNull());

    // Rocker mode
    sw.setSwitchType(IndustrialSwitch::SwitchType::Rocker);
    QPixmap pixRocker(sw.size());
    sw.render(&pixRocker);
    QVERIFY(!pixRocker.isNull());
}

void tst_IndustrialSwitch::extremeResizeNoCrash()
{
    IndustrialSwitch sw;
    sw.resize(2, 2);
    QPixmap pixSmall(sw.size());
    sw.render(&pixSmall);

    sw.resize(2560, 1440);
    QPixmap pixLarge(sw.size());
    sw.render(&pixLarge);
    QVERIFY(!pixLarge.isNull());
}

// #44: no pixel of the title or of a position label is painted over by the (lit) LED
void tst_IndustrialSwitch::ledDoesNotCoverLabels()
{
    const SwitchConfig c = fetchConfig();
    auto sw = makeSwitch(c, false, false);
    const std::vector<QPoint> text = textInk(*sw);
    const std::vector<QPoint> led = ledPixels(*sw);
    QVERIFY(!text.empty());
    QVERIFY(!led.empty());
    QCOMPARE(commonPixels(led, text), 0);
}

// #44: the closed guard leaves every label pixel exactly as with the guard open (the layout depends
// on the presence of the guard, not on its state), and the open guard paints over no label pixel
void tst_IndustrialSwitch::guardDoesNotCoverLabels()
{
    const SwitchConfig c = fetchConfig();
    auto closed = makeSwitch(c, true, false);
    auto open = makeSwitch(c, true, true);
    const std::vector<QPoint> closedText = textInk(*closed);
    const std::vector<QPoint> openText = textInk(*open);
    QVERIFY(!openText.empty());
    const int lost = static_cast<int>(openText.size()) - commonPixels(closedText, openText);
    QVERIFY2(closedText == openText, qPrintable(QStringLiteral("closed guard: %1 of %2 label pixels differ from the open-guard render")
                                                     .arg(lost).arg(openText.size())));
    const std::vector<QPoint> openGuard = guardPixels(*open);
    QVERIFY(!openGuard.empty());
    QCOMPARE(commonPixels(openGuard, openText), 0);
}

// #44: the guard, closed or open, is drawn inside the widget. QWidget::render() clips to the widget,
// so a guard that leaves it shows up as guard pixels on the outermost row or column of the widget.
void tst_IndustrialSwitch::guardStaysInsideWidget()
{
    const SwitchConfig c = fetchConfig();
    for (bool open : {false, true}) {
        auto sw = makeSwitch(c, true, open);
        if (!atLeastMinimum(*sw)) {
            noteReducedCriterion(*sw);
            return;
        }
        const std::vector<QPoint> guard = guardPixels(*sw);
        QVERIFY(!guard.empty());
        const QImage img = grabImage(*sw);
        int onBorder = 0;
        for (const QPoint &p : guard) {
            onBorder += (p.x() == 0 || p.y() == 0 || p.x() == img.width() - 1 || p.y() == img.height() - 1) ? 1 : 0;
        }
        QVERIFY2(onBorder == 0, qPrintable(QStringLiteral("%1 guard pixels on the widget border (guard %2)")
                                               .arg(onBorder).arg(open ? QStringLiteral("open") : QStringLiteral("closed"))));
    }
}

// #44: with the guard closed, every label reaches a WCAG contrast of at least 4.5:1 against what is
// behind it, measured on the half of its ink pixels that differ most from the background (glyph
// core) with the default colours. Each label is rendered alone; "behind" is the same render with a
// transparent text colour, so the layout is the same.
void tst_IndustrialSwitch::closedGuardLabelsReadable()
{
    const SwitchConfig c = fetchConfig();
    const SwitchTexts all;
    if (auto full = makeSwitch(c, true, false); !atLeastMinimum(*full)) {
        noteReducedCriterion(*full);
        return;
    }
    const QString labels[] = {all.title, all.on, all.off, all.center};
    QStringList report;
    double worst = 1e9;
    for (int i = 0; i < (c.positions == 3 ? 4 : 3); ++i) {
        SwitchTexts one;
        one.title = i == 0 ? labels[0] : QString();
        one.on = i == 1 ? labels[1] : QString();
        one.off = i == 2 ? labels[2] : QString();
        one.center = i == 3 ? labels[3] : QString();
        auto sw = makeSwitch(c, true, false, one);
        const QImage withText = grabImage(*sw);
        sw->setTextColor(QColor(0, 0, 0, 0));
        const QImage without = grabImage(*sw);
        struct Px { QPoint p; double d; };
        std::vector<Px> ink;
        for (const QPoint &p : differingPixels(withText, without)) {
            ink.push_back({p, std::abs(luminance(withText.pixel(p)) - luminance(without.pixel(p)))});
        }
        QVERIFY2(ink.size() > 10, qPrintable(QStringLiteral("label '%1' has no visible ink with the guard closed (fully hidden)").arg(labels[i])));
        std::sort(ink.begin(), ink.end(), [](const Px &a, const Px &b) { return a.d > b.d; });
        const size_t core = ink.size() / 2;
        double text = 0.0, back = 0.0;
        for (size_t k = 0; k < core; ++k) {
            text += luminance(withText.pixel(ink[k].p));
            back += luminance(without.pixel(ink[k].p));
        }
        text /= core;
        back /= core;
        const double ratio = (std::max(text, back) + 0.05) / (std::min(text, back) + 0.05);
        worst = std::min(worst, ratio);
        report << QStringLiteral("%1 %2:1").arg(labels[i]).arg(ratio, 0, 'f', 2);
    }
    QVERIFY2(worst >= 4.5, qPrintable(QStringLiteral("contrast below 4.5:1 with the guard closed: %1").arg(report.join(QStringLiteral(", ")))));
}

// #44: every label is drawn whole, inside the plate: its ink is as wide (within 1 device px) as the
// same label in a large switch of the same kind, where nothing can clip it. Rendered with and
// without a guard (open: see below).
void tst_IndustrialSwitch::labelsNotClipped()
{
    const SwitchConfig c = fetchConfig();
    SwitchConfig large = c;
    large.size = c.orientation == Qt::Vertical ? QSize(600, 800) : QSize(800, 400);
    const SwitchTexts all;
    const QString labels[] = {all.title, all.on, all.off, all.center};
    for (bool guard : {false, true}) {
        if (auto full = makeSwitch(c, guard, true); !atLeastMinimum(*full)) {
            noteReducedCriterion(*full);
            continue;
        }
        for (int i = 0; i < (c.positions == 3 ? 4 : 3); ++i) {
            SwitchTexts one;
            one.title = i == 0 ? labels[0] : QString();
            one.on = i == 1 ? labels[1] : QString();
            one.off = i == 2 ? labels[2] : QString();
            one.center = i == 3 ? labels[3] : QString();
            // With a guard, measured with the guard open: the layout depends on the presence of the
            // guard, not on its state, and the closed cover must not mix covering with clipping
            auto sw = makeSwitch(c, guard, true, one);
            auto reference = makeSwitch(large, guard, true, one);
            const QRect ink = boundingBox(textInk(*sw));
            const QRect full = boundingBox(textInk(*reference));
            QVERIFY(!full.isEmpty());
            QVERIFY2(std::abs(ink.width() - full.width()) <= 1,
                     qPrintable(QStringLiteral("label '%1' (guard %2) is %3 device px wide, %4 when nothing clips it")
                                    .arg(labels[i]).arg(guard).arg(ink.width()).arg(full.width())));
            const qreal dpr = grabImage(*sw).devicePixelRatio();
            const QRect plate = QRect(QPoint(0, 0), sw->size() * dpr).adjusted(qFloor(3 * dpr), qFloor(3 * dpr), -qFloor(3 * dpr), -qFloor(3 * dpr));
            QVERIFY2(plate.contains(ink), qPrintable(QStringLiteral("label '%1' ink outside the plate").arg(labels[i])));
        }
    }
}

// #44 (found by CI on Windows): with a font whose glyph ink extends past the advance width (bold
// serif), the layout draws the side labels so that their ink, measured here independently with
// QFontMetricsF::tightBoundingRect(), stays inside the space beside the guard: a right-aligned label
// ends its ink at the space's right edge, a left-aligned one starts it at the left edge.
void tst_IndustrialSwitch::labelInkBeyondAdvanceStaysInPlate()
{
    // Any font works for the check; DejaVu Serif bold has ink past the advance on both sides
    QFont serif = QApplication::font();
    serif.setFamily(QStringLiteral("DejaVu Serif"));
    const QFont labelFont = internal::switchLabelFont(serif);
    const QFontMetricsF fm(labelFont);
    auto inkLeft = [&](const QRectF &rect, Qt::Alignment align, const QString &text) {
        const double adv = fm.horizontalAdvance(text);
        const double x = (align & Qt::AlignRight) ? rect.right() - adv : (align & Qt::AlignHCenter) ? rect.center().x() - adv * 0.5 : rect.left();
        return x + fm.tightBoundingRect(text).left();
    };
    auto inkRight = [&](const QRectF &rect, Qt::Alignment align, const QString &text) {
        const double adv = fm.horizontalAdvance(text);
        const double x = (align & Qt::AlignRight) ? rect.right() - adv : (align & Qt::AlignHCenter) ? rect.center().x() - adv * 0.5 : rect.left();
        return x + fm.tightBoundingRect(text).right();
    };

    internal::SwitchLayoutInput in;
    in.font = serif;
    in.guard = true;
    in.title = QStringLiteral("EMERGENCY");
    in.on = QStringLiteral("ARMED");
    in.off = QStringLiteral("SAFE");
    in.center = QStringLiteral("AUTO");

    // Horizontal: OFF right-aligned left of the guard, ON left-aligned right of it
    in.orientation = Qt::Horizontal;
    in.positions = 2;
    in.size = QSize(260, 140);
    internal::SwitchLayout L = internal::layoutSwitch(in);
    QVERIFY(L.fits);
    const double offSpaceRight = L.guardOuter.left() - 2.0;
    const double onSpaceLeft = L.guardOuter.right() + 6.0;
    QVERIFY2(inkRight(L.offRect, L.offAlign, in.off) <= offSpaceRight + 1e-6,
             qPrintable(QStringLiteral("OFF ink ends at %1, its space at %2").arg(inkRight(L.offRect, L.offAlign, in.off)).arg(offSpaceRight)));
    QVERIFY2(inkLeft(L.onRect, L.onAlign, in.on) >= onSpaceLeft - 1e-6,
             qPrintable(QStringLiteral("ON ink starts at %1, its space at %2").arg(inkLeft(L.onRect, L.onAlign, in.on)).arg(onSpaceLeft)));

    // Vertical, 3 positions: centre label left-aligned right of the guard
    in.orientation = Qt::Vertical;
    in.positions = 3;
    in.size = QSize(260, 400);
    L = internal::layoutSwitch(in);
    QVERIFY(L.fits);
    const double centerSpaceLeft = L.guardOuter.right() + 4.0;
    QVERIFY2(inkLeft(L.centerRect, L.centerAlign, in.center) >= centerSpaceLeft - 1e-6,
             qPrintable(QStringLiteral("centre ink starts at %1, its space at %2").arg(inkLeft(L.centerRect, L.centerAlign, in.center)).arg(centerSpaceLeft)));
    QVERIFY2(inkRight(L.centerRect, L.centerAlign, in.center) <= L.plate.right() - 2.0 + 1e-6,
             qPrintable(QStringLiteral("centre ink ends at %1, past the plate").arg(inkRight(L.centerRect, L.centerAlign, in.center))));
}

void tst_IndustrialSwitch::widerFontFullCriterionAtMinimumSize_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<int>("orientation");
    QTest::addColumn<int>("positions");
    using T = IndustrialSwitch::SwitchType;
    for (T type : {T::ToggleLever, T::Rocker}) {
        for (Qt::Orientation o : {Qt::Vertical, Qt::Horizontal}) {
            for (int positions : {2, 3}) {
                QTest::addRow("%s %s %d-pos", type == T::Rocker ? "rocker" : "toggle", o == Qt::Vertical ? "V" : "H", positions)
                    << static_cast<int>(type) << static_cast<int>(o) << positions;
            }
        }
    }
}

// #44: with a wider font whose ink extends past the advance (DejaVu Serif bold), the full criterion
// holds at minimumSizeHint(), with the guard: no label clipped (ink as wide as in a large switch
// with the same font) or outside the plate, and neither the lit LED nor the guard covers a label.
// On platforms without DejaVu Serif, Qt substitutes another font; on the Windows CI (offscreen)
// there is no real font at all (box glyphs), so the wider-font case is exercised on Linux.
void tst_IndustrialSwitch::widerFontFullCriterionAtMinimumSize()
{
    QFETCH(int, type);
    QFETCH(int, orientation);
    QFETCH(int, positions);
    QFont serif = QApplication::font();
    serif.setFamily(QStringLiteral("DejaVu Serif"));
    const SwitchConfig c{static_cast<IndustrialSwitch::SwitchType>(type), static_cast<Qt::Orientation>(orientation), QSize(100, 100), positions};
    const SwitchConfig large{c.type, c.orientation, c.orientation == Qt::Vertical ? QSize(600, 800) : QSize(800, 400), positions};

    auto atMinimum = [&](bool open, const SwitchTexts &t) {
        auto sw = makeSwitch(c, true, open, t);
        sw->setFont(serif);
        sw->resize(sw->minimumSizeHint());
        return sw;
    };

    // No label covered by the LED or the guard
    auto closed = atMinimum(false, {});
    auto open = atMinimum(true, {});
    const std::vector<QPoint> closedText = textInk(*closed);
    const std::vector<QPoint> openText = textInk(*open);
    QVERIFY(!openText.empty());
    QVERIFY2(closedText == openText, "the closed guard changes label pixels at minimumSizeHint()");
    QCOMPARE(commonPixels(guardPixels(*open), openText), 0);
    QCOMPARE(commonPixels(ledPixels(*open), openText), 0);

    // No label clipped or outside the plate
    const SwitchTexts all;
    const QString labels[] = {all.title, all.on, all.off, all.center};
    for (int i = 0; i < (positions == 3 ? 4 : 3); ++i) {
        SwitchTexts one;
        one.title = i == 0 ? labels[0] : QString();
        one.on = i == 1 ? labels[1] : QString();
        one.off = i == 2 ? labels[2] : QString();
        one.center = i == 3 ? labels[3] : QString();
        // the size is that of the switch with all its labels
        auto sw = makeSwitch(c, true, true, one);
        sw->setFont(serif);
        sw->resize(open->size());
        auto reference = makeSwitch(large, true, true, one);
        reference->setFont(serif);
        const QRect ink = boundingBox(textInk(*sw));
        const QRect full = boundingBox(textInk(*reference));
        QVERIFY(!full.isEmpty());
        QVERIFY2(std::abs(ink.width() - full.width()) <= 1,
                 qPrintable(QStringLiteral("label '%1' is %2 device px wide at minimumSizeHint %3x%4, %5 when nothing clips it")
                                .arg(labels[i]).arg(ink.width()).arg(sw->width()).arg(sw->height()).arg(full.width())));
        const qreal dpr = grabImage(*sw).devicePixelRatio();
        const QRect plate = QRect(QPoint(0, 0), sw->size() * dpr).adjusted(qFloor(3 * dpr), qFloor(3 * dpr), -qFloor(3 * dpr), -qFloor(3 * dpr));
        QVERIFY2(plate.contains(ink), qPrintable(QStringLiteral("label '%1' ink outside the plate at minimumSizeHint").arg(labels[i])));
    }
}

void tst_IndustrialSwitch::sizeHintKeepsGuardedThreePositionSwitchReadable_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<int>("orientation");
    using T = IndustrialSwitch::SwitchType;
    for (T type : {T::ToggleLever, T::Rocker}) {
        for (Qt::Orientation o : {Qt::Vertical, Qt::Horizontal}) {
            QTest::addRow("%s %s", type == T::Rocker ? "rocker" : "toggle", o == Qt::Vertical ? "V" : "H")
                << static_cast<int>(type) << static_cast<int>(o);
        }
    }
}

// #44: at sizeHint() a switch with a guard and 3 positions is laid out without scaling the switch
// down (scale 1: the size it has when nothing needs room) and everything fits in the plate
void tst_IndustrialSwitch::sizeHintKeepsGuardedThreePositionSwitchReadable()
{
    QFETCH(int, type);
    QFETCH(int, orientation);
    const SwitchConfig c{static_cast<IndustrialSwitch::SwitchType>(type), static_cast<Qt::Orientation>(orientation), QSize(100, 100), 3};
    auto sw = makeSwitch(c, true, false);
    const QSize hint = sw->sizeHint();

    internal::SwitchLayoutInput in;
    in.size = hint;
    in.orientation = c.orientation;
    in.positions = 3;
    in.guard = true;
    in.font = sw->font();
    in.title = sw->label();
    in.on = sw->labelOn();
    in.off = sw->labelOff();
    in.center = sw->labelCenter();
    const internal::SwitchLayout layout = internal::layoutSwitch(in);
    QVERIFY2(layout.fits, qPrintable(QStringLiteral("layout does not fit at sizeHint %1x%2").arg(hint.width()).arg(hint.height())));
    QVERIFY2(layout.scale >= 1.0, qPrintable(QStringLiteral("switch scaled to %1 at sizeHint %2x%3")
                                                 .arg(layout.scale).arg(hint.width()).arg(hint.height())));
    const QSize min = sw->minimumSizeHint();
    QVERIFY2(hint.width() >= min.width() && hint.height() >= min.height(),
             qPrintable(QStringLiteral("sizeHint %1x%2 below minimumSizeHint %3x%4").arg(hint.width()).arg(hint.height()).arg(min.width()).arg(min.height())));
}

// #51: setFont() on a widget already painted refreshes its cached background: the next render is
// identical to that of a widget created with the new font. Before #51 the cache was invalidated only
// by the widget's own setters, resizeEvent() and (some widgets) PaletteChange, not by FontChange
void tst_IndustrialSwitch::fontChangeRefreshesCache()
{
    auto make = [](const QFont *font) {
        auto g = std::make_unique<IndustrialSwitch>();
        if (font) g->setFont(*font);
        g->setLabel(QStringLiteral("PUMP"));
        g->resize(180, 220);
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

// #183: with the focus the switch draws a solid ring in textColor() along the inside of the plate, from 2.25 to 4.25 px
// in from its edge. Only pixels of that band change, and none is a pixel of a text, of the LED or of the guard: the ring
// leaves out the boxes of the layout that come into the band (the texts, the glow of the LED, the closed and the open
// guard, 1 px around each). Every other pixel the pen covers in full is textColor, all around. Without a guard, with
// the guard closed and open, in every layout of the label tests
void tst_IndustrialSwitch::focusRingAlongThePlate()
{
    const SwitchConfig c = fetchConfig();
    // The texts of the label tests, and long ones that bring the labels and the LED to the edges of the plate
    const SwitchTexts longTexts{QStringLiteral("EMERGENCY STOP"), QStringLiteral("ARMED AND READY"), QStringLiteral("SAFE MODE"),
                                QStringLiteral("AUTOMATIC")};
    for (const SwitchTexts &texts : {SwitchTexts{}, longTexts})
    for (int guardMode : {0, 1, 2}) { // No guard, closed, open
        const QString where = QStringLiteral(" (%1, %2 texts)").arg(guardMode == 0 ? "no guard" : guardMode == 1 ? "guard closed" : "guard open",
                                                                     texts.on == longTexts.on ? "long" : "short");
        QWidget window;
        IndustrialSwitch *sw = makeSwitch(c, guardMode > 0, guardMode == 2, texts).release();
        sw->setParent(&window);
        auto *other = new QLineEdit(&window);
        sw->move(0, 0);
        other->setGeometry(0, sw->height() + 10, 60, 24);
        window.resize(std::max(sw->width(), 60), sw->height() + 40);
        QVERIFY(focusOn(*other));
        const QImage plain = grabImage(*sw);
        const std::vector<QPoint> ink = textInk(*sw);
        const std::vector<QPoint> led = ledPixels(*sw);
        const std::vector<QPoint> guard = guardMode > 0 ? guardPixels(*sw) : std::vector<QPoint>{};
        QVERIFY(focusOn(*sw));
        const QImage focused = grabImage(*sw);
        QCOMPARE(focused.size(), plain.size());

        const qreal dpr = focused.devicePixelRatio();
        const QRectF plate = QRectF(sw->rect()).adjusted(3, 3, -3, -3);
        const RoundedRect outer{plate.adjusted(2.25, 2.25, -2.25, -2.25), 3.75}; // Outer edge of the ring
        const RoundedRect inner{plate.adjusted(4.25, 4.25, -4.25, -4.25), 1.75}; // Inner edge of the ring
        const QPointF centre = plate.center();
        // The boxes the ring leaves out, from the layout shared by painting and tests
        internal::SwitchLayoutInput in;
        in.size = sw->size();
        in.orientation = sw->orientation();
        in.positions = sw->positionCount();
        in.guard = sw->hasSafetyGuard();
        in.font = sw->font();
        in.title = sw->label();
        in.on = sw->labelOn();
        in.off = sw->labelOff();
        in.center = sw->labelCenter();
        const internal::SwitchLayout layout = internal::layoutSwitch(in);
        std::vector<QRectF> leftOut;
        for (const QRectF &box : {layout.titleBox, layout.onBox, layout.offBox, layout.centerBox}) {
            if (!box.isEmpty()) {
                leftOut.push_back(box.adjusted(-1, -1, 1, 1));
            }
        }
        const double glow = internal::kSwitchLedGlow;
        leftOut.push_back(QRectF(layout.led.x() - glow - 1, layout.led.y() - glow - 1, 2 * glow + 2, 2 * glow + 2));
        if (sw->hasSafetyGuard()) {
            leftOut.push_back(layout.guardOuter.adjusted(-1, -1, 1, 1));
            leftOut.push_back(layout.openGuard.adjusted(-1, -1, 1, 1));
        }
        const auto isLeftOut = [&leftOut](const QRectF &square) {
            return std::any_of(leftOut.begin(), leftOut.end(), [&](const QRectF &box) { return box.intersects(square); });
        };
        const std::vector<QPoint> changed = differingPixels(plain, focused);
        QVERIFY2(!changed.empty(), qPrintable("no focus indicator" + where));
        for (const QPoint &p : changed) {
            const QRectF square(p.x() / dpr, p.y() / dpr, 1.0 / dpr, 1.0 / dpr);
            QVERIFY2(outer.meets(square) && !inner.containsAll(square),
                     qPrintable(QStringLiteral("pixel (%1, %2) changed outside the band of the ring").arg(p.x()).arg(p.y()) + where));
        }
        QCOMPARE(commonPixels(changed, ink), 0);
        QCOMPARE(commonPixels(changed, led), 0);
        QCOMPARE(commonPixels(changed, guard), 0);

        std::array<int, 72> perSector{};
        int off = 0;
        int checked = 0;
        QString first;
        for (int y = 0; y < focused.height(); ++y) {
            for (int x = 0; x < focused.width(); ++x) {
                const QRectF square(x / dpr, y / dpr, 1.0 / dpr, 1.0 / dpr);
                if (!outer.containsAll(square) || inner.meetsInside(square)) {
                    continue; // Not covered in full by the pen
                }
                const QPointF c2 = square.center() - centre;
                const double angle = std::fmod(std::atan2(c2.x(), -c2.y()) * 180.0 / M_PI + 360.0, 360.0);
                ++perSector[std::min(71, static_cast<int>(angle / 5.0))];
                if (isLeftOut(square)) {
                    continue; // The ring leaves this pixel out
                }
                const QColor under(plain.pixel(x, y));
                // Without focus the ring is not there: what is under it must be far from textColor, or the test
                // sees nothing
                QVERIFY2(std::max({std::abs(under.red() - sw->textColor().red()), std::abs(under.green() - sw->textColor().green()),
                                   std::abs(under.blue() - sw->textColor().blue())}) > 100,
                         qPrintable(QStringLiteral("at (%1, %2) the plate is too close to textColor").arg(x).arg(y) + where));
                ++checked;
                const QColor got(focused.pixel(x, y));
                const int distance = std::max({std::abs(got.red() - sw->textColor().red()), std::abs(got.green() - sw->textColor().green()),
                                               std::abs(got.blue() - sw->textColor().blue())});
                if (distance > 48 && off++ == 0) {
                    first = QStringLiteral("(%1, %2): rgb(%3, %4, %5)").arg(x).arg(y).arg(got.red()).arg(got.green()).arg(got.blue());
                }
            }
        }
        for (int i = 0; i < 72; ++i) {
            QVERIFY2(perSector[i] > 0, qPrintable(QStringLiteral("no pixel covered in full between %1 and %2 degrees").arg(i * 5).arg(i * 5 + 5) + where));
        }
        QVERIFY2(off == 0, qPrintable(QStringLiteral("%1 of %2 pixels of the ring are not textColor, the first at %3")
                                          .arg(off).arg(checked).arg(first) + where));
    }
}

void tst_IndustrialSwitch::focusTraversalReachesTheSwitch_data()
{
    QTest::addColumn<int>("guardMode"); // 0: no guard, 1: closed, 2: open
    QTest::newRow("no guard") << 0;
    QTest::newRow("guard closed") << 1;
    QTest::newRow("guard open") << 2;
}

// #183: Tab and Shift+Tab bring the focus to the switch and take it away, also with the guard closed; a click gives
// it the focus; with the focus, Space reaches the switch through the real path (the focus widget of the window)
void tst_IndustrialSwitch::focusTraversalReachesTheSwitch()
{
    QFETCH(int, guardMode);
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    auto *before = new QLineEdit(&window);
    auto *sw = new IndustrialSwitch(&window);
    auto *after = new QLineEdit(&window);
    layout->addWidget(before);
    layout->addWidget(sw);
    layout->addWidget(after);
    sw->setAnimated(false);
    sw->setHasSafetyGuard(guardMode > 0);
    sw->setGuardOpen(guardMode == 2);
    sw->setMinimumSize(120, 190);
    QVERIFY(focusOn(*before));

    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
    QVERIFY2(sw->hasFocus(), "Tab did not reach the switch");
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
    QVERIFY2(after->hasFocus(), "Tab did not leave the switch");
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Backtab);
    QVERIFY2(sw->hasFocus(), "Shift+Tab did not reach the switch");

    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Space);
    QCOMPARE(sw->position(), guardMode == 1 ? 0 : 1); // A closed guard opens instead
    QCOMPARE(sw->isGuardOpen(), guardMode > 0);

    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Backtab);
    QVERIFY2(before->hasFocus(), "Shift+Tab did not leave the switch");
    QTest::mouseClick(sw, Qt::LeftButton, Qt::NoModifier, QPoint(sw->width() / 2, sw->height() / 2));
    QVERIFY2(sw->hasFocus(), "a click did not give the focus");
}

// #183: two positions: role CheckBox, checkable and checked with the ON position, the label of the position as value
// text, no value interface, and the toggle action of Space
void tst_IndustrialSwitch::accessibleTwoPositions()
{
    IndustrialSwitch sw;
    sw.setAnimated(false);
    sw.setLabelOff(QStringLiteral("STOP"));
    sw.setLabelOn(QStringLiteral("RUN"));
    sw.setAccessibleName(QStringLiteral("Pump 1"));
    sw.setAccessibleDescription(QStringLiteral("Feed pump"));
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(&sw);
    QVERIFY(iface);
    QCOMPARE(iface->role(), QAccessible::CheckBox);
    QCOMPARE(iface->text(QAccessible::Name), QStringLiteral("Pump 1"));
    QCOMPARE(iface->text(QAccessible::Description), QStringLiteral("Feed pump"));
    QCOMPARE(iface->text(QAccessible::Value), QStringLiteral("STOP"));
    QVERIFY(iface->state().checkable);
    QVERIFY(!iface->state().checked);
    QVERIFY(!iface->state().readOnly);
    QVERIFY(!iface->valueInterface());
    QAccessibleActionInterface *actions = iface->actionInterface();
    QVERIFY(actions);
    QCOMPARE(actions->actionNames(), (QStringList{QAccessibleActionInterface::toggleAction(), QAccessibleActionInterface::setFocusAction()}));

    sw.setChecked(true);
    QCOMPARE(iface->text(QAccessible::Value), QStringLiteral("RUN"));
    QVERIFY(iface->state().checked);
    actions->doAction(QAccessibleActionInterface::toggleAction());
    QCOMPARE(sw.position(), 0);
    QVERIFY(!iface->state().checked);

    sw.setLabelOff(QString()); // Without a label, the number of the position
    QCOMPARE(iface->text(QAccessible::Value), QStringLiteral("0"));
}

// #183: three positions: role Slider with the value interface (position, 0 to 2, step 1), the label of the position
// as value text, the increase and decrease actions of the arrows; a value set by assistive technology is rounded and
// bound to the positions, and one that is not a finite number is ignored
void tst_IndustrialSwitch::accessibleThreePositions()
{
    IndustrialSwitch sw;
    sw.setAnimated(false);
    sw.setPositionCount(3);
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(&sw);
    QVERIFY(iface);
    QCOMPARE(iface->role(), QAccessible::Slider);
    QVERIFY(!iface->state().checkable);
    QAccessibleValueInterface *value = iface->valueInterface();
    QVERIFY(value);
    QCOMPARE(value->minimumValue().toInt(), 0);
    QCOMPARE(value->maximumValue().toInt(), 2);
    QCOMPARE(value->minimumStepSize().toInt(), 1);
    const QStringList texts{QStringLiteral("OFF"), QStringLiteral("AUTO"), QStringLiteral("ON")};
    for (int position = 0; position < 3; ++position) {
        sw.setPosition(position);
        QCOMPARE(value->currentValue().toInt(), position);
        QCOMPARE(iface->text(QAccessible::Value), texts.at(position));
        QVERIFY(!iface->state().checked);
    }
    sw.setLabelCenter(QString());
    sw.setPosition(1);
    QCOMPARE(iface->text(QAccessible::Value), QStringLiteral("1"));

    value->setCurrentValue(1.6);
    QCOMPARE(sw.position(), 2);
    value->setCurrentValue(0);
    QCOMPARE(sw.position(), 0);
    value->setCurrentValue(7);
    QCOMPARE(sw.position(), 2);
    value->setCurrentValue(std::numeric_limits<double>::quiet_NaN());
    value->setCurrentValue(QStringLiteral("not a number"));
    QCOMPARE(sw.position(), 2);

    QAccessibleActionInterface *actions = iface->actionInterface();
    QVERIFY(actions);
    QCOMPARE(actions->actionNames(),
             (QStringList{QAccessibleActionInterface::increaseAction(), QAccessibleActionInterface::decreaseAction(),
                          QAccessibleActionInterface::setFocusAction()}));
    actions->doAction(QAccessibleActionInterface::decreaseAction());
    QCOMPARE(sw.position(), 1);
    actions->doAction(QAccessibleActionInterface::increaseAction());
    actions->doAction(QAccessibleActionInterface::increaseAction()); // Already at the end
    QCOMPARE(sw.position(), 2);

    sw.setPositionCount(2); // The role follows the number of positions
    QCOMPARE(iface->role(), QAccessible::CheckBox);
    QVERIFY(!iface->valueInterface());
}

// #183: the name is accessibleName(), otherwise the title engraved on the plate (label()); a change of the title
// that changes the name is notified
void tst_IndustrialSwitch::accessibleNameFallsBackToTheTitle()
{
    IndustrialSwitch sw;
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(&sw);
    QVERIFY(iface);
    QCOMPARE(iface->text(QAccessible::Name), QString());
    AccessibleEvents events(sw);
    sw.setLabel(QStringLiteral("MAIN POWER"));
    QCOMPARE(iface->text(QAccessible::Name), QStringLiteral("MAIN POWER"));
    QCOMPARE(events.flush(), QStringLiteral("name"));
    sw.setAccessibleName(QStringLiteral("Main power switch"));
    QCOMPARE(iface->text(QAccessible::Name), QStringLiteral("Main power switch"));
    events.flush();
    sw.setLabel(QStringLiteral("POWER")); // The name does not change
    QCOMPARE(iface->text(QAccessible::Name), QStringLiteral("Main power switch"));
    QCOMPARE(events.flush(), QString());
}

void tst_IndustrialSwitch::accessibleClosedGuard_data()
{
    QTest::addColumn<int>("positions");
    QTest::newRow("2 positions") << 2;
    QTest::newRow("3 positions") << 3;
}

// #183: while the guard is closed the switch is read-only for assistive technology and has one action of its own,
// "Open guard" (setFocus, from QAccessibleWidget, stays);
// the other actions and a value set by assistive technology move nothing. Open, it has the actions of its positions
// and "Close guard"
void tst_IndustrialSwitch::accessibleClosedGuard()
{
    QFETCH(int, positions);
    IndustrialSwitch sw;
    sw.setAnimated(false);
    sw.setPositionCount(positions);
    sw.setHasSafetyGuard(true);
    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(&sw);
    QVERIFY(iface);
    QAccessibleActionInterface *actions = iface->actionInterface();
    QVERIFY(actions);
    QVERIFY(iface->state().readOnly);
    QCOMPARE(actions->actionNames(), (QStringList{QStringLiteral("Open guard"), QAccessibleActionInterface::setFocusAction()}));

    actions->doAction(QAccessibleActionInterface::toggleAction());
    actions->doAction(QAccessibleActionInterface::increaseAction());
    if (positions == 3) {
        iface->valueInterface()->setCurrentValue(2);
    }
    QCOMPARE(sw.position(), 0);
    QVERIFY(!sw.isGuardOpen());

    actions->doAction(QStringLiteral("Open guard"));
    QVERIFY(sw.isGuardOpen());
    QVERIFY(!iface->state().readOnly);
    const QStringList open = positions == 2
        ? QStringList{QAccessibleActionInterface::toggleAction(), QStringLiteral("Close guard"),
                      QAccessibleActionInterface::setFocusAction()}
        : QStringList{QAccessibleActionInterface::increaseAction(), QAccessibleActionInterface::decreaseAction(),
                      QStringLiteral("Close guard"), QAccessibleActionInterface::setFocusAction()};
    QCOMPARE(actions->actionNames(), open);
    actions->doAction(positions == 2 ? QAccessibleActionInterface::toggleAction() : QAccessibleActionInterface::increaseAction());
    QCOMPARE(sw.position(), 1);

    actions->doAction(QStringLiteral("Close guard"));
    QVERIFY(!sw.isGuardOpen());
    QVERIFY(iface->state().readOnly);
    actions->doAction(QStringLiteral("Close guard")); // Not available: nothing happens
    QVERIFY(!sw.isGuardOpen());
}

namespace {
// #204: the signals a switch emitted since \a position and \a toggled were made, as text: "position 1; toggled true"
QString positionSignals(QSignalSpy &position, QSignalSpy &toggled)
{
    QStringList out;
    for (const QList<QVariant> &args : std::as_const(position)) {
        out << QStringLiteral("position %1").arg(args.at(0).toInt());
    }
    for (const QList<QVariant> &args : std::as_const(toggled)) {
        out << QStringLiteral("toggled %1").arg(args.at(0).toBool() ? QStringLiteral("true") : QStringLiteral("false"));
    }
    position.clear();
    toggled.clear();
    return out.join(QStringLiteral("; "));
}
} // namespace

void tst_IndustrialSwitch::positionCountChangeNotifiesThePosition_data()
{
    QTest::addColumn<int>("countBefore");
    QTest::addColumn<int>("position");
    QTest::addColumn<int>("countAfter");
    QTest::addColumn<int>("expectedPosition");
    QTest::addColumn<QString>("expectedSignals");
    QTest::addColumn<QString>("expectedEvents");
    // The position is clamped: as setPosition()
    QTest::newRow("3 to 2 at position 2") << 3 << 2 << 2 << 1 << QStringLiteral("position 1; toggled true")
                                          << QStringLiteral("checked");
    // The position stays, isChecked() changes: toggled() alone (#204, decision of the maintainer)
    QTest::newRow("3 to 2 at position 1") << 3 << 1 << 2 << 1 << QStringLiteral("toggled true")
                                          << QStringLiteral("checked");
    QTest::newRow("2 to 3 at position 1") << 2 << 1 << 3 << 1 << QStringLiteral("toggled false")
                                          << QStringLiteral("value 1");
    // Neither the position nor isChecked() changes: nothing
    QTest::newRow("2 to 3 at position 0") << 2 << 0 << 3 << 0 << QString() << QString();
    QTest::newRow("3 to 2 at position 0") << 3 << 0 << 2 << 0 << QString() << QString();
}

// #204 item 5: setPositionCount() that clamps the position, or changes isChecked() (position == positionCount() - 1),
// tells it as setPosition() does: positionChanged() when the position changes, toggled() when the position or
// isChecked() changes, and the accessibility event of the new count. Before, only appearanceChanged() was emitted,
// so a connected slot or a screen reader kept the old state
void tst_IndustrialSwitch::positionCountChangeNotifiesThePosition()
{
    QFETCH(int, countBefore);
    QFETCH(int, position);
    QFETCH(int, countAfter);
    QFETCH(int, expectedPosition);
    QFETCH(QString, expectedSignals);
    QFETCH(QString, expectedEvents);
    IndustrialSwitch sw;
    sw.setAnimated(false);
    sw.setPositionCount(countBefore);
    sw.setPosition(position);
    QCOMPARE(sw.position(), position);
    QSignalSpy positionSpy(&sw, &IndustrialSwitch::positionChanged);
    QSignalSpy toggledSpy(&sw, &IndustrialSwitch::toggled);
    AccessibleEvents events(sw);

    sw.setPositionCount(countAfter);
    QCOMPARE(sw.positionCount(), countAfter);
    QCOMPARE(sw.position(), expectedPosition);
    QCOMPARE(sw.isChecked(), expectedPosition == countAfter - 1);
    QCOMPARE(internal::IndustrialSwitchTestAccess::leverPosition(sw), static_cast<double>(expectedPosition));
    QCOMPARE(positionSignals(positionSpy, toggledSpy), expectedSignals);
    QCOMPARE(events.flush(), expectedEvents);
}

// #204 item 5: a count that removes the position the lever is moving to stops the animation on the clamped position;
// the signals and the accessibility event tell that position once, and nothing follows when the animation would have
// ended. Before, the animation went on to the removed position
void tst_IndustrialSwitch::positionCountChangeStopsTheLeverOnTheClampedPosition()
{
    using Access = internal::IndustrialSwitchTestAccess;
    IndustrialSwitch sw;
    sw.setPositionCount(3);
    QVERIFY(sw.isAnimated());
    sw.setPosition(2); // The lever starts to move from 0 to 2
    QVERIFY(Access::leverAnimating(sw));
    QSignalSpy positionSpy(&sw, &IndustrialSwitch::positionChanged);
    QSignalSpy toggledSpy(&sw, &IndustrialSwitch::toggled);
    AccessibleEvents events(sw);

    sw.setPositionCount(2);
    QCOMPARE(sw.position(), 1);
    QVERIFY(!Access::leverAnimating(sw));
    QCOMPARE(Access::leverPosition(sw), 1.0);
    QCOMPARE(positionSignals(positionSpy, toggledSpy), QStringLiteral("position 1; toggled true"));
    QCOMPARE(events.flush(), QStringLiteral("checked"));

    QTest::qWait(300); // Longer than the animation (130 ms) would have run
    QCOMPARE(Access::leverPosition(sw), 1.0);
    QCOMPARE(positionSignals(positionSpy, toggledSpy), QString());
    QCOMPARE(events.flush(), QString());
}

void tst_IndustrialSwitch::accessibleEventsFollowThePosition_data()
{
    QTest::addColumn<int>("positions");
    QTest::newRow("2 positions") << 2;
    QTest::newRow("3 positions") << 3;
}

// #183: one event at every change of the position, from every source (setPosition(), keys, wheel, click, the actions
// and the value of assistive technology), none when the position does not change: with two positions a change of
// the checked state, with three a change of the value. A state change of read-only when the guard opens or closes,
// or is fitted
void tst_IndustrialSwitch::accessibleEventsFollowThePosition()
{
    QFETCH(int, positions);
    QWidget window;
    auto *sw = new IndustrialSwitch(&window);
    sw->setAnimated(false);
    sw->setPositionCount(positions);
    sw->resize(120, 190);
    window.resize(120, 190);
    QVERIFY(focusOn(*sw));
    const auto change = [positions](int position) {
        return positions == 2 ? QStringLiteral("checked") : QStringLiteral("value %1").arg(position);
    };

    AccessibleEvents events(*sw);
    sw->setPosition(1);
    QCOMPARE(events.flush(), change(1));
    sw->setPosition(1);
    QCOMPARE(events.flush(), QString());

    QTest::keyClick(sw, Qt::Key_Down);
    QCOMPARE(events.flush(), change(0));
    QTest::keyClick(sw, Qt::Key_Down); // Already at the start
    QCOMPARE(events.flush(), QString());
    QTest::keyClick(sw, Qt::Key_Space);
    QCOMPARE(events.flush(), change(1));

    QVERIFY(sendWheel(*sw, -120));
    QCOMPARE(events.flush(), change(0));

    // A click on the upper part of the switch: ON with three positions, a toggle with two
    const QRectF s = layoutOf(*sw).switchRect;
    QTest::mouseClick(sw, Qt::LeftButton, Qt::NoModifier, QPointF(s.center().x(), s.top() + s.height() * 0.1).toPoint());
    QCOMPARE(events.flush(), change(positions - 1));

    QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(sw);
    if (positions == 2) {
        iface->actionInterface()->doAction(QAccessibleActionInterface::toggleAction());
        QCOMPARE(events.flush(), change(0));
    } else {
        iface->actionInterface()->doAction(QAccessibleActionInterface::decreaseAction());
        QCOMPARE(events.flush(), change(1));
        iface->valueInterface()->setCurrentValue(0);
        QCOMPARE(events.flush(), change(0));
        iface->valueInterface()->setCurrentValue(0);
        QCOMPARE(events.flush(), QString());
    }

    sw->setHasSafetyGuard(true); // Fitted closed: read-only
    QCOMPARE(events.flush(), QStringLiteral("readOnly"));
    sw->setGuardOpen(true);
    QCOMPARE(events.flush(), QStringLiteral("readOnly"));
    sw->setGuardOpen(true);
    QCOMPARE(events.flush(), QString());
    sw->setGuardOpen(false);
    QCOMPARE(events.flush(), QStringLiteral("readOnly"));
    sw->setHasSafetyGuard(false); // No guard: not read-only
    QCOMPARE(events.flush(), QStringLiteral("readOnly"));
}

void tst_IndustrialSwitch::disabledDrawsTheMarkOnADisc_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<int>("orientation");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("positions");
    QTest::addColumn<int>("sizeMode");
    QTest::addColumn<int>("guard"); // 0 none, 1 closed, 2 open
    using T = IndustrialSwitch::SwitchType;
    for (T type : {T::ToggleLever, T::Rocker}) {
        for (Qt::Orientation o : {Qt::Vertical, Qt::Horizontal}) {
            for (int positions : {2, 3}) {
                for (int guard : {0, 1, 2}) {
                    const char *g[] = {"no guard", "guard closed", "guard open"};
                    QTest::addRow("%s %s %d-pos, %s", type == T::Rocker ? "rocker" : "toggle", o == Qt::Vertical ? "V" : "H",
                                  positions, g[guard])
                        << static_cast<int>(type) << static_cast<int>(o)
                        << (o == Qt::Vertical ? QSize(180, 220) : QSize(220, 120)) << positions << 0 << guard;
                }
                QTest::addRow("%s %s %d-pos, minimumSizeHint, guard closed", type == T::Rocker ? "rocker" : "toggle",
                              o == Qt::Vertical ? "V" : "H", positions)
                    << static_cast<int>(type) << static_cast<int>(o) << QSize() << positions << 2 << 1;
            }
        }
    }
}

// #243: disabled draws a ⊘ in textColor() at the centre of the body of the switch: 0.30 of the smaller side of the
// body, at least 12 px and at most 80 % of that side, on a disc of plateColor(), so the lever, the rocker or the guard
// under it do not decide its contrast (at least 3:1). Nothing outside the disc changes:
// the switch is not greyed out, and the labels, the LED and the guard read as before. Enabled again, the same pixels
void tst_IndustrialSwitch::disabledDrawsTheMarkOnADisc()
{
    const SwitchConfig c = fetchConfig();
    QFETCH(int, guard);
    auto sw = makeSwitch(c, guard != 0, guard == 2);
    sw->setFocusPolicy(Qt::NoFocus);
    const QImage plain = grabImage(*sw);
    sw->setEnabled(false);
    const QImage marked = grabImage(*sw);
    const QColor text = sw->textColor();
    sw->setTextColor(QColor(255 - text.red(), 255 - text.green(), 255 - text.blue()));
    const QImage inverted = grabImage(*sw);
    sw->setTextColor(text);

    const qreal dpr = marked.devicePixelRatio();
    const std::pair<QPointF, double> disc = internal::IndustrialSwitchTestAccess::disabledMarkDisc(*sw);
    const QPointF centre = disc.first;
    const double radius = disc.second;
    const QRectF body = layoutOf(*sw).switchRect;
    QVERIFY2(std::hypot(centre.x() - body.center().x(), centre.y() - body.center().y()) < 0.01, "the disc is not at the centre of the body");
    const double smaller = std::min(body.width(), body.height());
    const double side = std::min(std::max(0.3024 * smaller, 12.0), 0.80 * smaller);
    QVERIFY2(radius >= side * 0.5 && radius * 2.0 <= smaller, qPrintable(QStringLiteral("disc of %1 px for a mark of %2 px").arg(radius).arg(side)));
    const auto distance = [&](int x, int y) { return std::hypot((x + 0.5) / dpr - centre.x(), (y + 0.5) / dpr - centre.y()); };
    QRgb solid = 0;
    int ink = 0;
    QRect inkBox;
    for (int y = 0; y < marked.height(); ++y) {
        for (int x = 0; x < marked.width(); ++x) {
            const double d = distance(x, y);
            if (marked.pixel(x, y) != plain.pixel(x, y)) {
                QVERIFY2(d <= radius + 1.0, qPrintable(QStringLiteral("pixel (%1, %2) changes outside the disc").arg(x).arg(y)));
            }
            if (d > radius - 1.0) {
                continue;
            }
            if (marked.pixel(x, y) != inverted.pixel(x, y)) {
                ++ink;
                inkBox |= QRect(x, y, 1, 1);
                if (marked.pixel(x, y) == text.rgb()) {
                    solid = marked.pixel(x, y);
                }
            } else {
                QVERIFY2(marked.pixel(x, y) == sw->plateColor().rgb(),
                         qPrintable(QStringLiteral("pixel (%1, %2) inside the disc is neither the mark nor plateColor").arg(x).arg(y)));
            }
        }
    }
    QVERIFY2(ink > 0 && solid != 0, qPrintable(QStringLiteral("%1 pixels of the mark, none of them in textColor").arg(ink)));
    const double lighter = std::max(luminance(solid), luminance(sw->plateColor().rgb()));
    const double darker = std::min(luminance(solid), luminance(sw->plateColor().rgb()));
    QVERIFY2((lighter + 0.05) / (darker + 0.05) >= 3.0, "the mark against the disc: under 3:1");
    // The box of the ink: the side, plus at most one partly covered device pixel on each side
    const auto fits = [&](int extent) { return extent >= side * dpr - 1.0 && extent <= side * dpr + 2.0; };
    QVERIFY2(fits(inkBox.width()) && fits(inkBox.height()),
             qPrintable(QStringLiteral("the mark is %1 x %2 px; expected %3 px").arg(inkBox.width() / dpr).arg(inkBox.height() / dpr).arg(side)));

    // The shape: ring, bar, and the two halves clear
    const QRectF box = internal::IndustrialSwitchTestAccess::disabledMarkRect(*sw);
    const double s = box.width();
    const auto isInk = [&](const QPointF &p) {
        const int x = static_cast<int>(std::floor(p.x() * dpr));
        const int y = static_cast<int>(std::floor(p.y() * dpr));
        return marked.pixel(x, y) != inverted.pixel(x, y);
    };
    for (const QPointF &d : {QPointF(0.0, -0.42 * s), QPointF(0.0, 0.42 * s), QPointF(-0.42 * s, 0.0), QPointF(0.42 * s, 0.0), QPointF(0.0, 0.0)}) {
        QVERIFY2(isInk(centre + d), qPrintable(QStringLiteral("no ink at (%1, %2) from the centre").arg(d.x()).arg(d.y())));
    }
    for (const QPointF &d : {QPointF(0.156 * s, -0.156 * s), QPointF(-0.156 * s, 0.156 * s)}) {
        QVERIFY2(!isInk(centre + d), qPrintable(QStringLiteral("ink at (%1, %2) from the centre, in a half of the ⊘").arg(d.x()).arg(d.y())));
    }

    sw->setEnabled(true);
    QCOMPARE(grabImage(*sw), plain);
}

// #243: a disabled switch takes no operator input, from the mouse, the keys, the wheel or assistive technology (its
// actions and its value), so its guard is not opened or closed and it does not move; setPosition() and setGuardOpen()
// from the application still apply. Enabled again, assistive technology acts
void tst_IndustrialSwitch::disabledIgnoresTheOperatorInput()
{
    for (const int positions : {2, 3}) {
        IndustrialSwitch sw;
        sw.setAnimated(false);
        sw.setPositionCount(positions);
        sw.setHasSafetyGuard(true);
        sw.resize(180, 220);
        QAccessibleInterface *iface = QAccessible::queryAccessibleInterface(&sw);
        QVERIFY(iface && iface->actionInterface());
        QVERIFY(iface->valueInterface() || positions == 2); // The value interface: 3 positions only
        sw.setEnabled(false);
        QSignalSpy position(&sw, &IndustrialSwitch::positionChanged);
        QSignalSpy guardSpy(&sw, &IndustrialSwitch::guardToggled);
        const QRect r = sw.rect();
        QTest::mouseClick(&sw, Qt::LeftButton, Qt::NoModifier, r.center());
        for (const Qt::Key key : {Qt::Key_Space, Qt::Key_Return, Qt::Key_Up, Qt::Key_Down}) {
            QTest::keyClick(&sw, key);
        }
        sendWheel(sw, 120);
        const QStringList names = iface->actionInterface()->actionNames();
        for (const QString &name : {QStringLiteral("Open guard"), QStringLiteral("Close guard"),
                                    QAccessibleActionInterface::toggleAction(), QAccessibleActionInterface::increaseAction(),
                                    QAccessibleActionInterface::decreaseAction()}) {
            QVERIFY2(!names.contains(name), qPrintable(QStringLiteral("%1 offered while disabled").arg(name)));
            iface->actionInterface()->doAction(name);
        }
        sw.setGuardOpen(true); // The application may
        QCOMPARE(guardSpy.count(), 1);
        for (const QString &name : {QAccessibleActionInterface::toggleAction(), QAccessibleActionInterface::increaseAction(),
                                    QStringLiteral("Close guard")}) {
            QVERIFY2(!iface->actionInterface()->actionNames().contains(name), qPrintable(QStringLiteral("%1 offered while disabled").arg(name)));
            iface->actionInterface()->doAction(name);
        }
        if (iface->valueInterface()) {
            iface->valueInterface()->setCurrentValue(positions - 1);
        }
        QCOMPARE(sw.position(), 0);
        QCOMPARE(position.count(), 0);
        QVERIFY(sw.isGuardOpen());
        QCOMPARE(guardSpy.count(), 1);
        sw.setPosition(1);
        QCOMPARE(sw.position(), 1);

        // Control: enabled again, the action acts
        sw.setEnabled(true);
        iface->actionInterface()->doAction(QStringLiteral("Close guard"));
        QVERIFY(!sw.isGuardOpen());
    }
}

void tst_IndustrialSwitch::disableStopsTheDrag_data()
{
    QTest::addColumn<bool>("parentDisabled");
    QTest::addColumn<bool>("focused");
    for (const bool parentDisabled : {false, true}) {
        for (const bool focused : {true, false}) {
            QTest::addRow("%s, %s", parentDisabled ? "parent disabled" : "disabled", focused ? "with focus" : "without focus")
                << parentDisabled << focused;
        }
    }
}

// #243: the switch has no action to commit: a drag sets the position as the pointer moves. A disable stops the drag;
// the positions already taken stay, and a move after the switch is enabled again moves nothing until a new press
void tst_IndustrialSwitch::disableStopsTheDrag()
{
    QFETCH(bool, parentDisabled);
    QFETCH(bool, focused);
    QWidget parent;
    parent.resize(220, 300);
    auto *sw = new IndustrialSwitch(&parent);
    auto *other = new QLineEdit(&parent);
    sw->setAnimated(false);
    sw->resize(180, 220);
    other->move(0, 240);
    if (!focused) {
        sw->setFocusPolicy(Qt::NoFocus);
    }
    parent.show();
    QVERIFY(QTest::qWaitForWindowExposed(&parent));
    QVERIFY(focusOn(focused ? static_cast<QWidget &>(*sw) : static_cast<QWidget &>(*other)));
    const QRectF body = layoutOf(*sw).switchRect;
    const QPointF bottom(body.center().x(), body.bottom() - 4.0);
    const QPointF top(body.center().x(), body.top() + 4.0);
    const auto send = [&](QEvent::Type type, const QPointF &p) {
        const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, p, sw->mapToGlobal(p), button, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(sw, &event);
    };
    send(QEvent::MouseButtonPress, bottom);
    send(QEvent::MouseMove, top);
    const int taken = sw->position();
    QCOMPARE(taken, 1);
    QSignalSpy position(sw, &IndustrialSwitch::positionChanged);
    QVERIFY(ActionTest::disable(*sw, parentDisabled ? static_cast<QWidget &>(parent) : static_cast<QWidget &>(*sw), focused));
    QCOMPARE(sw->position(), taken);
    parent.setEnabled(true);
    sw->setEnabled(true);
    send(QEvent::MouseMove, bottom);
    QCOMPARE(sw->position(), taken);
    QCOMPARE(position.count(), 0);
    // Control: a new press and drag moves it
    send(QEvent::MouseButtonPress, top);
    send(QEvent::MouseMove, bottom);
    QCOMPARE(sw->position(), 0);
}

// #282: the title and the position labels, drawn into the background cache: lever and rocker, two and three
// positions, vertical and horizontal, guarded, at the minimum, wide and low, and larger
static std::vector<FontDpi::Case<IndustrialSwitch>> cacheTextCases()
{
    const auto lever = [](IndustrialSwitch &s) {
        s.setSwitchType(IndustrialSwitch::SwitchType::ToggleLever);
        s.setLabel(QStringLiteral("PUMP"));
    };
    const auto threeWay = [](IndustrialSwitch &s) {
        s.setSwitchType(IndustrialSwitch::SwitchType::ToggleLever);
        s.setPositionCount(3);
        s.setLabel(QStringLiteral("MODE"));
        s.setLabelOff(QStringLiteral("MAN"));
        s.setLabelCenter(QStringLiteral("OFF"));
        s.setLabelOn(QStringLiteral("AUTO"));
    };
    const auto rocker = [](IndustrialSwitch &s) {
        s.setSwitchType(IndustrialSwitch::SwitchType::Rocker);
        s.setOrientation(Qt::Horizontal);
        s.setHasSafetyGuard(true);
        s.setLabel(QStringLiteral("MAIN"));
    };
    return {
        {"lever, minimum", QSize(0, 0), lever},
        {"lever, 180 x 220", QSize(180, 220), lever},
        {"lever, wide and low", QSize(360, 0), lever},
        {"three positions, minimum", QSize(0, 0), threeWay},
        {"three positions, 240 x 260", QSize(240, 260), threeWay},
        {"rocker, horizontal, guarded, minimum", QSize(0, 0), rocker},
        {"rocker, horizontal, guarded, wide and low", QSize(420, 0), rocker},
    };
}

// Drops the background cache (a colour changed and restored), so that the next drawing draws it again
static void dropTheCache(IndustrialSwitch &s)
{
    const QColor text = s.textColor();
    s.setTextColor(text.lighter(150));
    s.setTextColor(text);
}

static void drawAgain(IndustrialSwitch &s)
{
    dropTheCache(s);
    (void)FontTest::render(s); // discarded
    dropTheCache(s);
}

void tst_IndustrialSwitch::cacheTextsAtTheWidgetDpi_data()
{
    FontDpi::addScreensAroundThePrimary();
}

void tst_IndustrialSwitch::cacheTextsAtTheWidgetDpi()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    FontDpi::checkCacheTextsAtTheWidgetDpi<IndustrialSwitch>(cacheTextCases(), dpr, dpi, drawAgain);
}

// #282: also the size hints: they were kept under a key without the DPI, so a move left the minimum of the old DPI
void tst_IndustrialSwitch::cacheTextsAfterADpiChange_data()
{
    FontDpi::addMovesAroundThePrimary();
}

void tst_IndustrialSwitch::cacheTextsAfterADpiChange()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    QFETCH(bool, fontFollows);
    FontDpi::checkCacheTextsAfterADpiChange<IndustrialSwitch>(cacheTextCases(), dpr, dpi, fontFollows, drawAgain);
}

void tst_IndustrialSwitch::sizeHintsFollowADpiChange_data()
{
    FontDpi::addMovesAroundThePrimary();
}

// #282: after a move to a screen of another logical DPI, the size hints are those of a switch created there (they were
// kept under a key that has the font but not its DPI). Every case of cacheTextCases(), before any repaint
void tst_IndustrialSwitch::sizeHintsFollowADpiChange()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    QFETCH(bool, fontFollows);
    const QFont font = FontDpi::cacheTestFont(dpi, dpi);
    for (const FontDpi::Case<IndustrialSwitch> &c : cacheTextCases()) {
        std::vector<std::unique_ptr<QWidget>> windows;
        auto *fresh = FontDpi::makeWidget(windows, c, dpr, dpi, &font);
        auto *moved = FontDpi::makeWidget(windows, c, dpr, FontDpi::pixmapDpi(), &font);
        const QSize before = moved->minimumSizeHint();
        (void)moved->sizeHint();
        moved->fakeDpi = dpi;
        FontDpi::sendMoveEvents(*moved, fontFollows);
        const QString what = QStringLiteral("%1, %2 to %3 DPI").arg(QLatin1String(c.name)).arg(FontDpi::pixmapDpi()).arg(dpi);
        QVERIFY2(fresh->minimumSizeHint() != before, qPrintable(what + QStringLiteral(": the same minimum at both DPIs")));
        QVERIFY2(moved->minimumSizeHint() == fresh->minimumSizeHint(),
                 qPrintable(what + QStringLiteral(": minimumSizeHint() %1 x %2, expected %3 x %4")
                                       .arg(moved->minimumSizeHint().width()).arg(moved->minimumSizeHint().height())
                                       .arg(fresh->minimumSizeHint().width()).arg(fresh->minimumSizeHint().height())));
        QVERIFY2(moved->sizeHint() == fresh->sizeHint(),
                 qPrintable(what + QStringLiteral(": sizeHint() %1 x %2, expected %3 x %4")
                                       .arg(moved->sizeHint().width()).arg(moved->sizeHint().height())
                                       .arg(fresh->sizeHint().width()).arg(fresh->sizeHint().height())));
    }
}

QTEST_MAIN(tst_IndustrialSwitch)
#include "tst_IndustrialSwitch.moc"


