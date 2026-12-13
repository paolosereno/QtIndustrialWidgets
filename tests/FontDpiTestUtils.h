/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "FontTestUtils.h"
#include "ScreenChangeTestUtils.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QString>
#include <QtGui/QFont>
#include <QtGui/QFontMetricsF>
#include <QtGui/QPixmap>
#include <QtTest/QtTest>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <memory>
#include <vector>

// #227: the texts that a widget sizes from its geometry follow the ratio of its font to the application font
// (#51, rule (b)), measured at the logical DPI of the widget. On a screen of another logical DPI than the primary
// (the test has one screen, at 96 DPI; the widget reads its DPI from metric(), see ScreenChange::FakeScreen):
// - applicationFontAtAnotherDpi: a widget given the application font, or a font set by pixel size that has the size
//   of the application font at that DPI, draws and sizes itself as one that inherits the application font;
// - widgetFontAcrossADpiChange: a widget given another font before the DPI changes draws and sizes itself as one
//   given that font after (FontTest::otherFont() at the size of the application font, or the font given, #64).
// Widget against widget: no fixed value, no reference drawn apart.
namespace FontDpi {

template <class W>
struct Case {
    const char *name;
    QSize size;
    std::function<void(W &)> configure;
};

// The screens of #227: logical DPI alone, and with a fractional device pixel ratio
inline void addScreens()
{
    QTest::addColumn<double>("dpr");
    QTest::addColumn<int>("dpi");
    QTest::addRow("DPI 120") << 1.0 << 120;
    QTest::addRow("DPI 144") << 1.0 << 144;
    QTest::addRow("DPR 1.5, DPI 144") << 1.5 << 144;
}

// A shown widget of \a c on a screen of \a dpr and \a dpi, with \a font if it is not null (setFont() after the
// configuration, as a user would). Owned by \a windows
template <class W>
ScreenChange::FakeScreen<W> *makeWidget(std::vector<std::unique_ptr<QWidget>> &windows, const Case<W> &c, double dpr,
                                        int dpi, const QFont *font)
{
    windows.push_back(std::make_unique<QWidget>());
    QWidget &window = *windows.back();
    auto *widget = new ScreenChange::FakeScreen<W>(&window);
    widget->fakeDpr = dpr;
    widget->fakeDpi = dpi;
    widget->setFocusPolicy(Qt::NoFocus);
    c.configure(*widget);
    if (font) widget->setFont(*font);
    widget->resize(c.size);
    window.resize(c.size);
    window.show();
    return widget;
}

// \a actual draws and sizes itself as \a expected. Reports through QtTest
inline void compareWidgets(QWidget &expected, QWidget &actual, const QString &what)
{
    QVERIFY2(QTest::qWaitForWindowExposed(expected.window()) && QTest::qWaitForWindowExposed(actual.window()),
             qPrintable(what + QStringLiteral(": window not exposed")));
    const QSize expectedMinimum = expected.minimumSizeHint();
    const QSize actualMinimum = actual.minimumSizeHint();
    QVERIFY2(actualMinimum == expectedMinimum,
             qPrintable(what + QStringLiteral(": minimumSizeHint() %1 x %2, expected %3 x %4")
                                   .arg(actualMinimum.width()).arg(actualMinimum.height())
                                   .arg(expectedMinimum.width()).arg(expectedMinimum.height())));
    const int differing = FontTest::differingPixelCount(FontTest::render(expected), FontTest::render(actual));
    QVERIFY2(differing == 0, qPrintable(what + QStringLiteral(": %1 pixels differ").arg(differing)));
}

template <class W>
void checkApplicationFontAtDpi(const std::vector<Case<W>> &cases, double dpr, int dpi)
{
    const QFont application = QApplication::font();
    QVERIFY2(application.pointSizeF() > 0.0, "the application font of the test is set in points");
    // The application font at this DPI, in pixels: 9 pt is 15 px at 120 DPI and 18 px at 144 DPI
    const double applicationPx = application.pointSizeF() * dpi / 72.0;
    QVERIFY2(applicationPx == std::round(applicationPx),
             qPrintable(QStringLiteral("%1 pt is not a whole number of px at %2 DPI").arg(application.pointSizeF()).arg(dpi)));
    QFont pixel = application;
    pixel.setPixelSize(static_cast<int>(applicationPx));
    for (const Case<W> &c : cases) {
        std::vector<std::unique_ptr<QWidget>> windows;
        auto *inherited = makeWidget(windows, c, dpr, dpi, nullptr);
        QCOMPARE(inherited->logicalDpiY(), dpi);
        QCOMPARE(inherited->devicePixelRatioF(), dpr);
        auto *set = makeWidget(windows, c, dpr, dpi, &application);
        auto *sized = makeWidget(windows, c, dpr, dpi, &pixel);
        compareWidgets(*inherited, *set, QStringLiteral("%1, setFont(application font)").arg(QLatin1String(c.name)));
        if (QTest::currentTestFailed()) return;
        compareWidgets(*inherited, *sized,
                       QStringLiteral("%1, the application font set as %2 px").arg(QLatin1String(c.name)).arg(applicationPx));
        if (QTest::currentTestFailed()) return;
    }
}

template <class W>
void checkWidgetFontAcrossDpiChange(const std::vector<Case<W>> &cases, double dpr, int dpi, const QFont *font = nullptr)
{
    const QFont other = font ? *font : FontTest::otherFont(QApplication::font());
    for (const Case<W> &c : cases) {
        std::vector<std::unique_ptr<QWidget>> windows;
        // Given the font at 96 DPI and drawn there, then on the new screen
        auto *moved = makeWidget(windows, c, 1.0, 96, &other);
        QVERIFY(QTest::qWaitForWindowExposed(moved->window()));
        (void)moved->minimumSizeHint();
        (void)FontTest::render(*moved);
        moved->fakeDpr = dpr;
        moved->fakeDpi = dpi;
        QCOMPARE(moved->logicalDpiY(), dpi);
        moved->repaint();
        // Given the font on the new screen
        auto *fresh = makeWidget(windows, c, dpr, dpi, &other);
        compareWidgets(*fresh, *moved, QStringLiteral("%1, other font set before the DPI change").arg(QLatin1String(c.name)));
        if (QTest::currentTestFailed()) return;
    }
}

// #64: the screens of addScreens(), each with FontTest::otherFont() (factor 0) and with the application font 2 times
// larger (factor 2), for checkWidgetFontAcrossDpiChangeAfterADiscardedDrawing(); \a otherName names the first
inline void addScreensWithFonts(const char *otherName = "other font")
{
    QTest::addColumn<double>("dpr");
    QTest::addColumn<int>("dpi");
    QTest::addColumn<double>("factor"); // 0: the other font, else the application font that many times larger
    struct Screen {
        const char *name;
        double dpr;
        int dpi;
    };
    const Screen screens[] = {{"DPI 120", 1.0, 120}, {"DPI 144", 1.0, 144}, {"DPR 1.5, DPI 144", 1.5, 144}};
    for (const double factor : {0.0, 2.0}) {
        for (const Screen &screen : screens) {
            QTest::addRow("%s, %s", screen.name, factor == 0.0 ? otherName : "2x font") << screen.dpr << screen.dpi << factor;
        }
    }
}

// #64: checkWidgetFontAcrossDpiChange() with \a font, where each widget draws once more after the drawing on show (and,
// for the moved widget, on the new screen) through \a drawAgain, which discards that drawing; the next drawings are
// compared, exactly (option (a) of #64: in a process, the first drawing of a glyph at a size not drawn before can differ
// from the later ones in its antialiasing)
template <class W>
void checkWidgetFontAcrossDpiChangeAfterADiscardedDrawing(const std::vector<Case<W>> &cases, double dpr, int dpi,
                                                          const QFont &font, const std::function<void(W &)> &drawAgain)
{
    for (const Case<W> &c : cases) {
        std::vector<std::unique_ptr<QWidget>> windows;
        // Given the font at 96 DPI and drawn there, then on the new screen
        auto *moved = makeWidget(windows, c, 1.0, 96, &font);
        QVERIFY(QTest::qWaitForWindowExposed(moved->window()));
        (void)moved->minimumSizeHint();
        (void)FontTest::render(*moved);
        moved->fakeDpr = dpr;
        moved->fakeDpi = dpi;
        QCOMPARE(moved->logicalDpiY(), dpi);
        moved->repaint();
        // Given the font on the new screen
        auto *fresh = makeWidget(windows, c, dpr, dpi, &font);
        QVERIFY(QTest::qWaitForWindowExposed(fresh->window()));
        drawAgain(*moved);
        drawAgain(*fresh);
        compareWidgets(*fresh, *moved, QStringLiteral("%1, font set before the DPI change").arg(QLatin1String(c.name)));
        if (QTest::currentTestFailed()) return;
    }
}

// #282: the logical DPI of every pixmap, that of the primary screen (a widget that draws into a cache pixmap draws there)
inline int pixmapDpi()
{
    return QPixmap(1, 1).logicalDpiY();
}

// #282: screens of a logical DPI above the primary's (5/4 and 3/2 of it, also with a fractional device pixel ratio)
// and below it (3/4 of it), as fractions of the DPI of the pixmaps, so the same on every platform
inline void addScreensAroundThePrimary()
{
    QTest::addColumn<double>("dpr");
    QTest::addColumn<int>("dpi");
    const int primary = pixmapDpi();
    struct Screen {
        double dpr;
        int numerator;
        int denominator;
    };
    const Screen screens[] = {{1.0, 5, 4}, {1.0, 3, 2}, {1.5, 3, 2}, {1.0, 3, 4}, {1.5, 3, 4}};
    for (const Screen &screen : screens) {
        const int dpi = primary * screen.numerator / screen.denominator;
        QTest::addRow("DPR %s, DPI %d, primary %d DPI", qPrintable(QString::number(screen.dpr)), dpi, primary)
            << screen.dpr << dpi;
    }
}

// #282: the application font at the point size that has, at \a dpi, the pixel size of the application font at the
// larger of \a screenDpi and the DPI of the pixmaps (so that no font of the #282 tests is below the application font)
inline QFont cacheTestFont(int dpi, int screenDpi)
{
    const QFont application = QApplication::font();
    QFont font = application;
    font.setPointSizeF(application.pointSizeF() * std::max(screenDpi, pixmapDpi()) / static_cast<double>(dpi));
    return font;
}

// #282: \a widgets resized to \a c.size, where a side of 0 is that side of the minimum of the first (from
// minimumSizeHint() up, wide and low included)
template <class W>
void resizeToCase(const Case<W> &c, std::initializer_list<QWidget *> widgets)
{
    if (c.size.width() > 0 && c.size.height() > 0) return;
    const QSize minimum = (*widgets.begin())->minimumSizeHint();
    const QSize size(c.size.width() > 0 ? c.size.width() : minimum.width(),
                     c.size.height() > 0 ? c.size.height() : minimum.height());
    for (QWidget *w : widgets) {
        w->resize(size);
        w->window()->resize(size);
    }
}

// #282: a widget that draws its texts into a cache pixmap draws them at its own logical DPI, not at that of the pixmap
// (the primary screen). Widget against widget: on a screen of \a dpr and \a dpi, given cacheTestFont(), it draws and
// sizes itself as on a screen of the same \a dpr and of the DPI of the primary, given cacheTestFont() there: the same
// pixel size. Before the comparison each widget draws once more through \a drawAgain, which discards that drawing
// (option (a) of #64). A side of 0 in a case is that side of the minimum
template <class W>
void checkCacheTextsAtTheWidgetDpi(const std::vector<Case<W>> &cases, double dpr, int dpi,
                                   const std::function<void(W &)> &drawAgain)
{
    const int primary = pixmapDpi();
    QVERIFY2(dpi != primary, qPrintable(QStringLiteral("the widget DPI %1 is that of the primary").arg(dpi)));
    QVERIFY2(QApplication::font().pointSizeF() > 0.0, "the application font of the test is set in points");
    const QFont onScreen = cacheTestFont(dpi, dpi);
    const QFont onPrimary = cacheTestFont(primary, dpi);
    for (const Case<W> &c : cases) {
        std::vector<std::unique_ptr<QWidget>> windows;
        auto *widget = makeWidget(windows, c, dpr, dpi, &onScreen);
        auto *reference = makeWidget(windows, c, dpr, primary, &onPrimary);
        QCOMPARE(widget->logicalDpiY(), dpi);
        QCOMPARE(reference->logicalDpiY(), primary);
        resizeToCase(c, {reference, widget});
        QVERIFY(QTest::qWaitForWindowExposed(widget->window()) && QTest::qWaitForWindowExposed(reference->window()));
        drawAgain(*widget);
        drawAgain(*reference);
        compareWidgets(*reference, *widget,
                       QStringLiteral("%1, %2 pt at %3 DPI against %4 pt at %5 DPI")
                           .arg(QLatin1String(c.name)).arg(onScreen.pointSizeF()).arg(dpi)
                           .arg(onPrimary.pointSizeF()).arg(primary));
        if (QTest::currentTestFailed()) return;
    }
}

// #282: the screens of addScreensAroundThePrimary(), each reached by a move in the two ways Qt has (column "fontFollows"):
// - the widget font follows the new DPI: Qt before 6.6 brings it there on QEvent::ScreenChangeInternal, Qt 6.6 and
//   later on QEvent::DevicePixelRatioChange, which it sends only when the device pixel ratio changes;
// - the widget font keeps the old DPI: Qt 6.6 and later when only the logical DPI changes (qtbase v6.6.3,
//   QWidget::event() updates the font on DevicePixelRatioChange only, and QWindowPrivate::updateDevicePixelRatio()
//   sends that event only for a new device pixel ratio)
inline void addMovesAroundThePrimary()
{
    QTest::addColumn<double>("dpr");
    QTest::addColumn<int>("dpi");
    QTest::addColumn<bool>("fontFollows");
    const int primary = pixmapDpi();
    struct Screen {
        double dpr;
        int numerator;
        int denominator;
    };
    const Screen screens[] = {{1.0, 5, 4}, {1.0, 3, 2}, {1.5, 3, 2}, {1.0, 3, 4}, {1.5, 3, 4}};
    for (const bool fontFollows : {true, false}) {
        for (const Screen &screen : screens) {
            const int dpi = primary * screen.numerator / screen.denominator;
            QTest::addRow("DPR %s, DPI %d, primary %d DPI, font %s", qPrintable(QString::number(screen.dpr)), dpi,
                          primary, fontFollows ? "follows" : "kept")
                << screen.dpr << dpi << fontFollows;
        }
    }
}

// Whether the font of \a w is at the logical DPI of \a w (QFontMetricsF without a device measures at the DPI of the
// font)
inline bool fontAtWidgetDpi(const QWidget &w)
{
    return QFontMetricsF(w.font()).height() == QFontMetricsF(w.font(), &w).height();
}

// The events of a move of \a w to its new screen (fakeDpi already set), as Qt sends them: see addMovesAroundThePrimary()
inline void sendMoveEvents(QWidget &w, bool fontFollows)
{
    QEvent screenChange(QEvent::ScreenChangeInternal);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    QCoreApplication::sendEvent(&w, &screenChange);
    if (fontFollows) {
        QEvent dprChange(QEvent::DevicePixelRatioChange);
        QCoreApplication::sendEvent(&w, &dprChange);
    }
#else
    // Before Qt 6.6 ScreenChangeInternal brings the font to the new DPI: the font kept is a move without it
    if (fontFollows) QCoreApplication::sendEvent(&w, &screenChange);
#endif
}

// #282: after a move from a screen of the DPI of the primary to one of \a dpi (the same \a dpr: only the logical DPI
// changes), with the widget font brought to the new DPI or not (\a fontFollows, see addMovesAroundThePrimary()), the
// widget measures and draws at the new DPI: it draws and sizes itself as a widget on that screen from the start, given
// the same font, and tells its layout of the new minimum once. The new widget draws once more through \a drawAgain first
// (option (a) of #64: the glyphs at that size are drawn once before the comparison); the moved widget does not, so its
// cache is the one drawn after the move
template <class W>
void checkCacheTextsAfterADpiChange(const std::vector<Case<W>> &cases, double dpr, int dpi, bool fontFollows,
                                    const std::function<void(W &)> &drawAgain)
{
    const int primary = pixmapDpi();
    QVERIFY2(dpi != primary, qPrintable(QStringLiteral("the widget DPI %1 is that of the primary").arg(dpi)));
    const QFont font = cacheTestFont(dpi, dpi);
    for (const Case<W> &c : cases) {
        const QString what = QStringLiteral("%1, moved from %2 to %3 DPI, font %4")
                                 .arg(QLatin1String(c.name)).arg(primary).arg(dpi)
                                 .arg(QLatin1String(fontFollows ? "follows" : "kept"));
        std::vector<std::unique_ptr<QWidget>> windows;
        auto *fresh = makeWidget(windows, c, dpr, dpi, &font);
        auto *moved = makeWidget(windows, c, dpr, primary, &font);
        resizeToCase(c, {fresh, moved});
        QVERIFY(QTest::qWaitForWindowExposed(fresh->window()) && QTest::qWaitForWindowExposed(moved->window()));
        const QSize before = moved->minimumSizeHint();
        (void)FontTest::render(*moved); // the cache at the DPI of the primary
        QCoreApplication::sendPostedEvents(moved->window(), QEvent::LayoutRequest);
        drawAgain(*fresh);

        ScreenChange::LayoutRequests requests;
        moved->window()->installEventFilter(&requests);
        moved->fakeDpi = dpi;
        QCOMPARE(moved->logicalDpiY(), dpi);
        sendMoveEvents(*moved, fontFollows);
        QVERIFY2(fontAtWidgetDpi(*moved) == fontFollows,
                 qPrintable(what + QStringLiteral(": the move did not give the font of the scenario")));
        moved->repaint();
        QCoreApplication::sendPostedEvents(moved->window(), QEvent::LayoutRequest);
        if (fresh->minimumSizeHint() != before) {
            QVERIFY2(requests.count > 0, qPrintable(what + QStringLiteral(": the minimum changed and the layout got no request")));
        }
        compareWidgets(*fresh, *moved, what);
        if (QTest::currentTestFailed()) return;
        // Once: the next repaints on this screen do not disturb the layout
        requests.count = 0;
        moved->repaint();
        moved->repaint();
        QCoreApplication::sendPostedEvents(moved->window(), QEvent::LayoutRequest);
        QVERIFY2(requests.count == 0, qPrintable(what + QStringLiteral(": %1 layout requests after the move").arg(requests.count)));
        moved->window()->removeEventFilter(&requests);
    }
}

} // namespace FontDpi
