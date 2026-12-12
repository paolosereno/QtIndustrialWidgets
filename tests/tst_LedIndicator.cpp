// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtTest/QtTest>
#include <QtIndustrialWidgets/LedIndicator.h>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPalette>
#include <QtGui/QPixmap>
#include <QtWidgets/QHBoxLayout>

#include "FontTestUtils.h"
#include "TextInkTestUtils.h"
#include "ScreenChangeTestUtils.h"
#include "internal/LedIndicatorTestAccess.h"
#include "internal/RasterMargin.h"

using namespace QtIndustrialWidgets;
using internal::LedIndicatorTestAccess;
using internal::LedLayout;

namespace {

// The LED with a label rendered on a known background, at the screen device pixel ratio
// (QT_SCALE_FACTOR in ctest), without the window background
QImage renderLed(LedIndicator &led)
{
    const qreal dpr = led.devicePixelRatioF();
    QImage img((QSizeF(led.size()) * dpr).toSize(), QImage::Format_ARGB32);
    img.setDevicePixelRatio(dpr);
    img.fill(QColor(30, 36, 48));
    QPainter p(&img);
    led.render(&p, QPoint(), QRegion(), QWidget::RenderFlags());
    p.end();
    return img;
}

void setPaletteText(LedIndicator &led, const QColor &color)
{
    QPalette pal = led.palette();
    pal.setColor(QPalette::WindowText, color);
    led.setPalette(pal);
}

// #221, #223: the geometry of a paint of the LED at its current size (the test hook)
LedLayout paintedLayout(LedIndicator &led)
{
    renderLed(led);
    return LedIndicatorTestAccess::lastLayout(led);
}

QString rectText(const QRectF &r)
{
    return QStringLiteral("(%1, %2 %3x%4)").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
}

// #221, #223: at the current size of a LED with a label, the label is drawn whole (its line box inside the widget)
// and the lamp, inside the widget, keeps off it. Reports failures through QtTest
void checkLabelClear(LedIndicator &led, const QString &where)
{
    const LedLayout layout = paintedLayout(led);
    const QRectF widget(QPointF(0.0, 0.0), QSizeF(led.size()));
    const QString what = QStringLiteral("%1, \"%2\" at %3x%4: lamp %5, label box %6")
                             .arg(where, led.labelText()).arg(led.width()).arg(led.height())
                             .arg(rectText(layout.lamp), rectText(layout.labelBox));
    QVERIFY2(!layout.lamp.isEmpty(), qPrintable(what + QStringLiteral(": no lamp")));
    QVERIFY2(!layout.labelBox.isEmpty(), qPrintable(what + QStringLiteral(": no label")));
    QVERIFY2(layout.labelBox.left() >= 0.0 && layout.labelBox.right() <= widget.right()
                 && layout.labelBox.top() >= 0.0 && layout.labelBox.bottom() <= widget.bottom(),
             qPrintable(what + QStringLiteral(": the label is not inside the widget")));
    QVERIFY2(layout.lamp.left() >= 0.0 && layout.lamp.right() <= widget.right() && layout.lamp.top() >= 0.0
                 && layout.lamp.bottom() <= widget.bottom(),
             qPrintable(what + QStringLiteral(": the lamp is not inside the widget")));
    QVERIFY2(!layout.lamp.intersects(layout.labelBox) && layout.lamp.right() <= layout.labelBox.left(),
             qPrintable(what + QStringLiteral(": the lamp reaches the label")));
}

// The labels of the reports of #221 and #223
QStringList issueLabels()
{
    return {QStringLiteral("RUN"),    QStringLiteral("WARN"),   QStringLiteral("FAULT"),
            QStringLiteral("AUX PUMP"), QStringLiteral("PUMP A"), QStringLiteral("VALVE C")};
}

// The width of the lamp of an unlabelled LED at its 16x16 minimum: a labelled LED never draws a smaller one
double minimumLampWidth()
{
    LedIndicator led;
    led.resize(led.minimumSizeHint());
    return paintedLayout(led).lamp.width();
}

// #223: the label columns of the tests from the minimum up: the labels of the reports, both shapes, and a larger font
void addLabelColumns()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<LedIndicator::LedShape>("shape");
    QTest::addColumn<double>("fontScale");
}

void applyLabelColumns(LedIndicator &led, const QString &text, LedIndicator::LedShape shape, double fontScale)
{
    if (fontScale != 1.0) led.setFont(FontTest::scaledFont(fontScale));
    led.setShape(shape);
    led.setLabelText(text);
}

} // namespace

class tst_LedIndicator : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void defaultValues();
    void stateAndToggling();
    void signalEmission();
    void shapes();
    void blinking();
    void clickableMouseInteraction();
    void renderOffscreen();
    void extremeResizeNoCrash();
    void labelUsesTextColor();
    void textColorDefaultFollowsPalette();
    void textColorSignal();
    void minimumKeepsLabelsInNarrowLayout();
    void minimumHoldsWholeLabel_data();
    void minimumHoldsWholeLabel();
    void minimumWithoutLabel();
    void minimumFollowsTextAndFont();
    void minimumFollowsScreen_data();
    void minimumFollowsScreen();
    void labelWholeAtSizeHintWidth_data();
    void labelWholeAtSizeHintWidth();
    void labelClearFromMinimumUp_data();
    void labelClearFromMinimumUp();
    void labelInkInsideBoxAndClearOfLamp_data();
    void labelInkInsideBoxAndClearOfLamp();
};

void tst_LedIndicator::defaultValues()
{
    LedIndicator led;
    QCOMPARE(led.isOn(), true);
    QCOMPARE(led.isBlinking(), false);
    QCOMPARE(led.shape(), LedIndicator::LedShape::Circular);
    QCOMPARE(led.isClickable(), false);
}

void tst_LedIndicator::stateAndToggling()
{
    LedIndicator led;
    led.setOn(false);
    QCOMPARE(led.isOn(), false);

    led.toggle();
    QCOMPARE(led.isOn(), true);

    led.setOff();
    QCOMPARE(led.isOn(), false);
}

void tst_LedIndicator::signalEmission()
{
    LedIndicator led;
    led.setOn(false);

    QSignalSpy spy(&led, &LedIndicator::stateChanged);
    led.setOn(true);

    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.takeFirst().at(0).toBool(), true);
}

void tst_LedIndicator::shapes()
{
    LedIndicator led;
    led.setShape(LedIndicator::LedShape::Rectangular);
    QCOMPARE(led.shape(), LedIndicator::LedShape::Rectangular);

    led.setShape(LedIndicator::LedShape::Circular);
    QCOMPARE(led.shape(), LedIndicator::LedShape::Circular);
}

void tst_LedIndicator::blinking()
{
    LedIndicator led;
    led.setBlinking(true);
    QVERIFY(led.isBlinking());

    led.setBlinkRateMs(150);
    QCOMPARE(led.blinkRateMs(), 150);

    led.setBlinking(false);
    QVERIFY(!led.isBlinking());
}

void tst_LedIndicator::clickableMouseInteraction()
{
    LedIndicator led;
    led.setClickable(true);
    led.setOn(false);

    QSignalSpy clickSpy(&led, &LedIndicator::clicked);
    QSignalSpy stateSpy(&led, &LedIndicator::stateChanged);

    QTest::mouseClick(&led, Qt::LeftButton);

    QCOMPARE(clickSpy.count(), 1);
    QCOMPARE(stateSpy.count(), 1);
    QCOMPARE(led.isOn(), true);
}

void tst_LedIndicator::renderOffscreen()
{
    LedIndicator led;
    led.setOn(true);
    led.setShape(LedIndicator::LedShape::Circular);
    led.setLabelText(QStringLiteral("RUN"));
    led.resize(60, 60);

    QPixmap pix(led.size());
    led.render(&pix);
    QVERIFY(!pix.isNull());

    led.setShape(LedIndicator::LedShape::Rectangular);
    QPixmap pixRect(led.size());
    led.render(&pixRect);
    QVERIFY(!pixRect.isNull());
}

void tst_LedIndicator::extremeResizeNoCrash()
{
    LedIndicator led;
    led.resize(1, 1);
    QPixmap pixSmall(led.size());
    led.render(&pixSmall);

    led.resize(1920, 1080);
    QPixmap pixLarge(led.size());
    led.render(&pixLarge);
    QVERIFY(!pixLarge.isNull());
}

// #45: the label is drawn in textColor. The same colour reached two ways must give the same image:
// A = palette WindowText #ff00ff with textColor unset, B = palette WindowText #00ff00 with textColor
// #ff00ff. Only the label uses WindowText, so B must equal A exactly. A must differ from the render
// with WindowText #00ff00 (the label is there and drawn in that colour).
void tst_LedIndicator::labelUsesTextColor()
{
    LedIndicator led(QColor(46, 204, 113));
    led.setLabelText(QStringLiteral("RUN"));
    led.setOn(true);
    led.resize(140, 56);

    setPaletteText(led, QColor(255, 0, 255));
    const QImage a = renderLed(led);
    setPaletteText(led, QColor(0, 255, 0));
    const QImage green = renderLed(led);
    led.setTextColor(QColor(255, 0, 255));
    const QImage b = renderLed(led);

    QVERIFY(a != green);
    QVERIFY2(b == a, "the label is not drawn in textColor (render differs from the same colour via the palette)");
}

// #45: by default (invalid textColor) the label follows QPalette::WindowText, as before; setting an
// invalid colour again restores that
void tst_LedIndicator::textColorDefaultFollowsPalette()
{
    LedIndicator led(QColor(46, 204, 113));
    led.setLabelText(QStringLiteral("RUN"));
    led.resize(140, 56);
    QVERIFY(!led.textColor().isValid());

    setPaletteText(led, QColor(255, 0, 255));
    const QImage magenta = renderLed(led);
    setPaletteText(led, QColor(0, 255, 0));
    const QImage initial = renderLed(led);
    QVERIFY2(initial != magenta, "the label does not follow QPalette::WindowText");

    led.setTextColor(Qt::magenta);
    QVERIFY(renderLed(led) != initial);
    led.setTextColor(QColor());
    QVERIFY(!led.textColor().isValid());
    QCOMPARE(renderLed(led), initial);
}

// #45: appearanceChanged is emitted once per change of textColor, not when the same colour is set
void tst_LedIndicator::textColorSignal()
{
    LedIndicator led;
    QSignalSpy spy(&led, &LedIndicator::appearanceChanged);
    led.setTextColor(Qt::red);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(led.textColor(), QColor(Qt::red));
    led.setTextColor(Qt::red);
    QCOMPARE(spy.count(), 1);
    led.setTextColor(QColor());
    QCOMPARE(spy.count(), 2);
    led.setTextColor(QColor());
    QCOMPARE(spy.count(), 2);
}

// #221: three labelled LEDs in a row narrower than their size hints (the report: a window resized to 160x60). The
// layout must not give a LED less than its minimum, and that minimum keeps its whole label clear of the lamp
void tst_LedIndicator::minimumKeepsLabelsInNarrowLayout()
{
    QWidget window;
    auto *row = new QHBoxLayout(&window);
    QList<LedIndicator *> leds;
    for (const QString &text : {QStringLiteral("PUMP A"), QStringLiteral("PUMP B"), QStringLiteral("VALVE C")}) {
        auto *led = new LedIndicator(&window);
        led->setLabelText(text);
        row->addWidget(led);
        leds.append(led);
    }
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.resize(160, 60);
    QCoreApplication::sendPostedEvents(&window, QEvent::LayoutRequest);
    for (LedIndicator *led : leds) {
        const QString where = QStringLiteral("window %1x%2 (minimum %3x%4)")
                                  .arg(window.width()).arg(window.height())
                                  .arg(window.minimumSizeHint().width()).arg(window.minimumSizeHint().height());
        QVERIFY2(led->width() >= led->minimumSizeHint().width(), qPrintable(where));
        checkLabelClear(*led, where);
        if (QTest::currentTestFailed()) return;
    }
}

void tst_LedIndicator::minimumHoldsWholeLabel_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<LedIndicator::LedShape>("shape");
    QTest::addColumn<double>("fontScale");
    for (const QString &text : issueLabels()) {
        QTest::addRow("%s, circular", qPrintable(text)) << text << LedIndicator::LedShape::Circular << 1.0;
        QTest::addRow("%s, rectangular", qPrintable(text)) << text << LedIndicator::LedShape::Rectangular << 1.0;
        QTest::addRow("%s, 1.5x font", qPrintable(text)) << text << LedIndicator::LedShape::Circular << 1.5;
    }
}

// #221: at its minimumSizeHint() a labelled LED draws its whole label, clear of the lamp, and its minimum is at least
// as wide as the text
void tst_LedIndicator::minimumHoldsWholeLabel()
{
    QFETCH(QString, text);
    QFETCH(LedIndicator::LedShape, shape);
    QFETCH(double, fontScale);
    LedIndicator led;
    if (fontScale != 1.0) led.setFont(FontTest::scaledFont(fontScale));
    led.setShape(shape);
    led.setLabelText(text);
    const QSize minimum = led.minimumSizeHint();
    QVERIFY2(minimum.width() >= QFontMetricsF(led.font(), &led).horizontalAdvance(text),
             qPrintable(QStringLiteral("minimum %1x%2").arg(minimum.width()).arg(minimum.height())));
    led.resize(minimum);
    checkLabelClear(led, QStringLiteral("minimumSizeHint()"));
}

// #221: without a label the minimum stays 16x16, also after a label is removed
void tst_LedIndicator::minimumWithoutLabel()
{
    LedIndicator led;
    QCOMPARE(led.minimumSizeHint(), QSize(16, 16));
    led.setShape(LedIndicator::LedShape::Rectangular);
    QCOMPARE(led.minimumSizeHint(), QSize(16, 16));
    led.setLabelText(QStringLiteral("AUX PUMP"));
    QVERIFY(led.minimumSizeHint() != QSize(16, 16));
    led.setLabelText(QString());
    QCOMPARE(led.minimumSizeHint(), QSize(16, 16));
}

// #221: the minimum follows the text and the font of the label, and a layout gets the new minimum (updateGeometry())
void tst_LedIndicator::minimumFollowsTextAndFont()
{
    QWidget window;
    auto *row = new QHBoxLayout(&window);
    row->setContentsMargins(0, 0, 0, 0);
    auto *led = new LedIndicator(&window);
    led->setLabelText(QStringLiteral("RUN"));
    row->addWidget(led);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCoreApplication::sendPostedEvents(&window, QEvent::LayoutRequest);
    const QSize run = led->minimumSizeHint();
    QCOMPARE(row->minimumSize(), run);

    led->setLabelText(QStringLiteral("AUX PUMP"));
    QCoreApplication::sendPostedEvents(&window, QEvent::LayoutRequest);
    const QSize aux = led->minimumSizeHint();
    QVERIFY2(aux.width() > run.width(),
             qPrintable(QStringLiteral("minimum width %1 for RUN, %2 for AUX PUMP").arg(run.width()).arg(aux.width())));
    QCOMPARE(row->minimumSize(), aux);
    led->resize(aux);
    checkLabelClear(*led, QStringLiteral("minimum after setLabelText()"));
    if (QTest::currentTestFailed()) return;

    led->setFont(FontTest::scaledFont(2.0));
    QCoreApplication::sendPostedEvents(&window, QEvent::LayoutRequest);
    const QSize larger = led->minimumSizeHint();
    QVERIFY2(larger.width() > aux.width(),
             qPrintable(QStringLiteral("minimum width %1, %2 with the 2x font").arg(aux.width()).arg(larger.width())));
    QCOMPARE(row->minimumSize(), larger);
    led->resize(larger);
    checkLabelClear(*led, QStringLiteral("minimum after setFont()"));
}

void tst_LedIndicator::minimumFollowsScreen_data()
{
    ScreenChange::addScreens();
}

// #221: on a screen of another logical DPI the text, and so the minimum, of a labelled LED changes: the widget and its
// layout get the minimum of a LED made on that screen, and the pixels are the same (ScreenChangeTestUtils.h)
void tst_LedIndicator::minimumFollowsScreen()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    bool minimumChanged = false;
    ScreenChange::checkScreenChange<LedIndicator>(
        [](LedIndicator &led) { led.setLabelText(QStringLiteral("AUX PUMP")); }, dpr, dpi, &minimumChanged);
    if (QTest::currentTestFailed()) return;
    if (dpi != 96) QVERIFY2(minimumChanged, "the minimum of the labelled LED does not follow the logical DPI");
}

void tst_LedIndicator::labelWholeAtSizeHintWidth_data()
{
    addLabelColumns();
    QTest::addColumn<int>("height");
    for (const QString &text : {QStringLiteral("RUN"), QStringLiteral("WARN"), QStringLiteral("FAULT"),
                                QStringLiteral("AUX PUMP")}) {
        for (int height : {33, 40, 60, 118}) {
            QTest::addRow("%s, height %d", qPrintable(text), height)
                << text << LedIndicator::LedShape::Circular << 1.0 << height;
            QTest::addRow("%s, height %d, rectangular", qPrintable(text), height)
                << text << LedIndicator::LedShape::Rectangular << 1.0 << height;
        }
    }
}

// #223: at its sizeHint() width a labelled LED draws its whole label at any height (the heights of the report: 33, 40,
// and 60 with setFixedHeight(), 118 in a generated example), and the lamp keeps off it
void tst_LedIndicator::labelWholeAtSizeHintWidth()
{
    QFETCH(QString, text);
    QFETCH(LedIndicator::LedShape, shape);
    QFETCH(double, fontScale);
    QFETCH(int, height);
    LedIndicator led;
    applyLabelColumns(led, text, shape, fontScale);
    led.resize(led.sizeHint().width(), height);
    checkLabelClear(led, QStringLiteral("sizeHint() width"));
    if (QTest::currentTestFailed()) return;
    QVERIFY2(paintedLayout(led).lamp.width() >= minimumLampWidth(),
             qPrintable(QStringLiteral("lamp %1 px wide").arg(paintedLayout(led).lamp.width())));
}

void tst_LedIndicator::labelClearFromMinimumUp_data()
{
    addLabelColumns();
    for (const QString &text : {QStringLiteral("RUN"), QStringLiteral("AUX PUMP")}) {
        QTest::addRow("%s, circular", qPrintable(text)) << text << LedIndicator::LedShape::Circular << 1.0;
        QTest::addRow("%s, rectangular", qPrintable(text)) << text << LedIndicator::LedShape::Rectangular << 1.0;
        QTest::addRow("%s, 1.5x font", qPrintable(text)) << text << LedIndicator::LedShape::Circular << 1.5;
        QTest::addRow("%s, 2x font", qPrintable(text)) << text << LedIndicator::LedShape::Rectangular << 2.0;
    }
}

// #221, #223: from minimumSizeHint() up, in both directions and at the wide and short and the narrow and tall sizes,
// the label is drawn whole and the lamp keeps off it; the lamp is never smaller than that of the 16x16 minimum, and
// where the width leaves room it is as large as the height allows (min(height - 4, 36) px, as before)
void tst_LedIndicator::labelClearFromMinimumUp()
{
    QFETCH(QString, text);
    QFETCH(LedIndicator::LedShape, shape);
    QFETCH(double, fontScale);
    LedIndicator led;
    applyLabelColumns(led, text, shape, fontScale);
    const QSize minimum = led.minimumSizeHint();
    const double smallestLamp = minimumLampWidth();
    for (int dw : {0, 1, 2, 3, 5, 8, 13, 21, 34, 400}) {
        for (int dh : {0, 1, 2, 3, 5, 8, 13, 17, 18, 19, 20, 21, 24, 34, 55, 400}) {
            led.resize(minimum.width() + dw, minimum.height() + dh);
            const QString where = QStringLiteral("minimum %1x%2 + (%3, %4)")
                                      .arg(minimum.width()).arg(minimum.height()).arg(dw).arg(dh);
            checkLabelClear(led, where);
            if (QTest::currentTestFailed()) return;
            const double lamp = paintedLayout(led).lamp.width();
            QVERIFY2(lamp >= smallestLamp,
                     qPrintable(QStringLiteral("%1: lamp %2 px, the 16x16 minimum draws %3 px")
                                    .arg(where).arg(lamp).arg(smallestLamp)));
            if (dw == 400) {
                QVERIFY2(lamp == std::min(led.height() - 4.0, 36.0),
                         qPrintable(QStringLiteral("%1: lamp %2 px with room to spare").arg(where).arg(lamp)));
            }
        }
    }
}

void tst_LedIndicator::labelInkInsideBoxAndClearOfLamp_data()
{
    addLabelColumns();
    QTest::addColumn<QString>("size");
    for (const QString &text : {QStringLiteral("RUN"), QStringLiteral("WARN"), QStringLiteral("FAULT"),
                                QStringLiteral("AUX PUMP")}) {
        for (const QString &size : {QStringLiteral("minimum"), QStringLiteral("hint, height 33"),
                                    QStringLiteral("hint, height 40"), QStringLiteral("hint, height 60"),
                                    QStringLiteral("hint, height 118"), QStringLiteral("wide and short"),
                                    QStringLiteral("narrow and tall")}) {
            QTest::addRow("%s, %s", qPrintable(text), qPrintable(size))
                << text << LedIndicator::LedShape::Circular << 1.0 << size;
        }
        QTest::addRow("%s, hint, height 60, rectangular", qPrintable(text))
            << text << LedIndicator::LedShape::Rectangular << 1.0 << QStringLiteral("hint, height 60");
        QTest::addRow("%s, minimum, 2x font", qPrintable(text))
            << text << LedIndicator::LedShape::Circular << 2.0 << QStringLiteral("minimum");
    }
}

// #221, #223, on the pixels: the ink of the label (the pixels that change with textColor) lies inside the line box of
// the label as laid out, widened by kRasterMargin, and no pixel of it is on the lamp. With the glyphs of the label in
// the font, the ink covers the whole text: it reaches both ends of the ink box that the metrics give
// (tightBoundingRect() at the origin of the label) to within kRasterMargin. Without them (no font: each glyph a box) the
// weaker property: there is ink in the cell of the last character, so no glyph is cut off
void tst_LedIndicator::labelInkInsideBoxAndClearOfLamp()
{
    QFETCH(QString, text);
    QFETCH(LedIndicator::LedShape, shape);
    QFETCH(double, fontScale);
    QFETCH(QString, size);
    LedIndicator led;
    applyLabelColumns(led, text, shape, fontScale);
    const QSize minimum = led.minimumSizeHint();
    if (size == QLatin1String("minimum")) {
        led.resize(minimum);
    } else if (size == QLatin1String("wide and short")) {
        led.resize(minimum.width() + 400, minimum.height());
    } else if (size == QLatin1String("narrow and tall")) {
        led.resize(minimum.width(), minimum.height() + 400);
    } else {
        led.resize(led.sizeHint().width(), size.section(QLatin1Char(' '), -1).toInt());
    }

    led.setTextColor(Qt::white);
    const QImage white = renderLed(led);
    const LedLayout layout = LedIndicatorTestAccess::lastLayout(led);
    led.setTextColor(Qt::red);
    const QImage red = renderLed(led);
    const qreal dpr = white.devicePixelRatio();
    const QVector<QPoint> ink = TextInk::differingPixels(white, red);
    const QString where = QStringLiteral("%1x%2 (DPR %3): lamp %4, label box %5")
                              .arg(led.width()).arg(led.height()).arg(dpr)
                              .arg(rectText(layout.lamp), rectText(layout.labelBox));
    QVERIFY2(!ink.isEmpty(), qPrintable(where + QStringLiteral(": no ink of the label")));

    const QRectF allowed = layout.labelBox.adjusted(-internal::kRasterMargin, -internal::kRasterMargin,
                                                    internal::kRasterMargin, internal::kRasterMargin);
    QRectF inkBox;
    for (const QPoint &p : ink) {
        const QRectF pixel(p.x() / dpr, p.y() / dpr, 1.0 / dpr, 1.0 / dpr);
        inkBox = inkBox.isNull() ? pixel : inkBox.united(pixel);
        QVERIFY2(pixel.left() >= allowed.left() && pixel.right() <= allowed.right() && pixel.top() >= allowed.top()
                     && pixel.bottom() <= allowed.bottom(),
                 qPrintable(QStringLiteral("%1: ink pixel %2 outside the label box + kRasterMargin")
                                .arg(where, rectText(pixel))));
        QVERIFY2(!pixel.intersects(layout.lamp),
                 qPrintable(QStringLiteral("%1: ink pixel %2 on the lamp").arg(where, rectText(pixel))));
    }

    const QFontMetricsF fm(led.font(), &led);
    if (FontTest::glyphsInFont(led.font(), {text})) {
        const QRectF tight = fm.tightBoundingRect(text).translated(layout.labelOrigin);
        QVERIFY2(inkBox.left() <= tight.left() + internal::kRasterMargin
                     && inkBox.right() >= tight.right() - internal::kRasterMargin,
                 qPrintable(QStringLiteral("%1: ink %2 does not cover the text %3")
                                .arg(where, rectText(inkBox), rectText(tight))));
    } else {
        const double lastCell = layout.labelOrigin.x() + fm.horizontalAdvance(text.chopped(1));
        QVERIFY2(inkBox.right() > lastCell,
                 qPrintable(QStringLiteral("%1: no ink right of %2, the last character is cut off")
                                .arg(where).arg(lastCell)));
    }
}

QTEST_MAIN(tst_LedIndicator)
#include "tst_LedIndicator.moc"


