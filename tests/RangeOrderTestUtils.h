// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#pragma once

// #204 item 4: setMinimum() and setMaximum() independent of the order of the calls. A minimum at or above the maximum
// moves the maximum, a maximum at or below the minimum moves the minimum, both keeping the span; a range that this
// gives and that is not finite, or has lost its span to rounding, leaves the call ignored. Used by the tests of
// RadialGauge, LinearGauge, CircularBargraph, TankDisplay, LevelMeter and StripChart.

#include <QtCore/QList>
#include <QtCore/QMetaMethod>
#include <QtCore/QPointF>
#include <QtCore/QString>
#include <QtTest/QSignalSpy>
#include <QtTest/QtTest>

#include <limits>
#include <memory>
#include <vector>

namespace RangeOrderTest {

// Rows on a widget with the range 0-100: up to two calls ("min" or "max" and the value; "" for none) and the ranges
// that rangeChanged() must report, in order (none: the calls change nothing)
inline void addRows()
{
    QTest::addColumn<QString>("first");
    QTest::addColumn<double>("firstValue");
    QTest::addColumn<QString>("second");
    QTest::addColumn<double>("secondValue");
    QTest::addColumn<QList<QPointF>>("ranges");

    constexpr double kMax = std::numeric_limits<double>::max();
    constexpr double kInf = std::numeric_limits<double>::infinity();
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    const QString none;
    QTest::newRow("200-300, minimum first") << "min" << 200.0 << "max" << 300.0 << QList<QPointF>{{200, 300}};
    QTest::newRow("200-300, maximum first")
        << "max" << 300.0 << "min" << 200.0 << QList<QPointF>{{0, 300}, {200, 300}};
    QTest::newRow("-150 to -50, minimum first")
        << "min" << -150.0 << "max" << -50.0 << QList<QPointF>{{-150, 100}, {-150, -50}};
    QTest::newRow("-150 to -50, maximum first") << "max" << -50.0 << "min" << -150.0 << QList<QPointF>{{-150, -50}};
    QTest::newRow("minimum on the maximum") << "min" << 100.0 << none << 0.0 << QList<QPointF>{{100, 200}};
    QTest::newRow("maximum on the minimum") << "max" << 0.0 << none << 0.0 << QList<QPointF>{{-100, 0}};
    QTest::newRow("minimum below the maximum") << "min" << 50.0 << none << 0.0 << QList<QPointF>{{50, 100}};
    QTest::newRow("maximum above the minimum") << "max" << 150.0 << none << 0.0 << QList<QPointF>{{0, 150}};
    QTest::newRow("minimum 1e308, span lost") << "min" << 1e308 << none << 0.0 << QList<QPointF>{};
    QTest::newRow("maximum -1e308, span lost") << "max" << -1e308 << none << 0.0 << QList<QPointF>{};
    QTest::newRow("minimum DBL_MAX") << "min" << kMax << none << 0.0 << QList<QPointF>{};
    QTest::newRow("maximum -DBL_MAX") << "max" << -kMax << none << 0.0 << QList<QPointF>{};
    QTest::newRow("minimum +inf") << "min" << kInf << none << 0.0 << QList<QPointF>{};
    QTest::newRow("maximum -inf") << "max" << -kInf << none << 0.0 << QList<QPointF>{};
    QTest::newRow("minimum NaN") << "min" << kNaN << none << 0.0 << QList<QPointF>{};
    QTest::newRow("maximum NaN") << "max" << kNaN << none << 0.0 << QList<QPointF>{};
}

// The accessors of one widget class: the range of the rows is set by setMinimum()/setMaximum()
template <class W>
struct Accessors {
    void (W::*setMinimum)(double);
    void (W::*setMaximum)(double);
    void (W::*setRange)(double, double);
    double (W::*minimum)() const;
    double (W::*maximum)() const;
    const char *rangeSignal; // the name of the signal that reports the range
};

// Two widgets from \a make, with the range 0-100: the calls of the row on one, setRange() with the expected ranges on
// the other. The range signal reports the ranges of the row, and every signal of class W is emitted the same number of
// times with the same arguments on both, so the effects of the calls are those of setRange() (value, state, limits).
// Reports failures through QtTest
template <class W, class Make>
void check(Make make, const Accessors<W> &a)
{
    QFETCH(QString, first);
    QFETCH(double, firstValue);
    QFETCH(QString, second);
    QFETCH(double, secondValue);
    QFETCH(QList<QPointF>, ranges);

    std::unique_ptr<W> widget = make();
    std::unique_ptr<W> reference = make();
    QCOMPARE(((*widget).*a.minimum)(), 0.0);
    QCOMPARE(((*widget).*a.maximum)(), 100.0);

    std::vector<std::unique_ptr<QSignalSpy>> spies;
    std::vector<std::unique_ptr<QSignalSpy>> referenceSpies;
    QList<QByteArray> names;
    int rangeIndex = -1;
    const QMetaObject &meta = W::staticMetaObject;
    for (int i = meta.methodOffset(); i < meta.methodCount(); ++i) {
        const QMetaMethod method = meta.method(i);
        if (method.methodType() != QMetaMethod::Signal) continue;
        if (method.name() == a.rangeSignal) rangeIndex = int(spies.size());
        names.append(method.methodSignature());
        spies.push_back(std::make_unique<QSignalSpy>(widget.get(), method));
        referenceSpies.push_back(std::make_unique<QSignalSpy>(reference.get(), method));
    }
    QVERIFY(rangeIndex >= 0);

    const auto apply = [&](const QString &call, double value) {
        if (call == QLatin1String("min")) ((*widget).*a.setMinimum)(value);
        if (call == QLatin1String("max")) ((*widget).*a.setMaximum)(value);
    };
    apply(first, firstValue);
    apply(second, secondValue);
    for (const QPointF &range : ranges) ((*reference).*a.setRange)(range.x(), range.y());

    const QPointF expected = ranges.isEmpty() ? QPointF(0, 100) : ranges.last();
    QCOMPARE(((*widget).*a.minimum)(), expected.x());
    QCOMPARE(((*widget).*a.maximum)(), expected.y());

    QList<QPointF> reported;
    for (const QList<QVariant> &arguments : *spies[rangeIndex]) {
        reported.append(QPointF(arguments.at(0).toDouble(), arguments.at(1).toDouble()));
    }
    QCOMPARE(reported, ranges);

    for (std::size_t i = 0; i < spies.size(); ++i) {
        const QList<QList<QVariant>> &emitted = *spies[i];
        const QList<QList<QVariant>> &expectedEmitted = *referenceSpies[i];
        QVERIFY2(emitted == expectedEmitted,
                 qPrintable(QStringLiteral("%1: %2 emissions, setRange() gives %3")
                                .arg(QString::fromLatin1(names.at(int(i))))
                                .arg(emitted.size())
                                .arg(expectedEmitted.size())));
    }
}

} // namespace RangeOrderTest
