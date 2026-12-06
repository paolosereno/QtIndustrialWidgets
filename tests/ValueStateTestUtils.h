/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Checks of the value state (#151) shared by the gauges with the same API (RadialGauge, LinearGauge): setRange(),
// setValue(), value(), rawValue(), valueState() and the valueChanged() / valueStateChanged() signals.

#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtTest/QtTest>

#include <QtIndustrialWidgets/ValueState.h>

#include <cmath>
#include <limits>

namespace ValueStateTest {

// valueState(), value() and rawValue() after each input: finite, out of range, ±Inf and NaN; and the properties
template <typename Gauge>
void checkStateAndRawValue()
{
    using QtIndustrialWidgets::ValueState;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    Gauge gauge;
    gauge.setRange(0.0, 100.0);
    QCOMPARE(gauge.valueState(), ValueState::Valid);

    struct Step {
        double input;
        ValueState state;
        double value;
    };
    const Step steps[] = {
        {50.0, ValueState::Valid, 50.0},        {150.0, ValueState::Overrange, 100.0},
        {inf, ValueState::Overrange, 100.0},    {-20.0, ValueState::Underrange, 0.0},
        {-inf, ValueState::Underrange, 0.0},    {100.0, ValueState::Valid, 100.0},
        {0.0, ValueState::Valid, 0.0},          {nan, ValueState::Invalid, nan},
        {75.0, ValueState::Valid, 75.0},
    };
    for (const Step &step : steps) {
        gauge.setValue(step.input);
        const QString where = QStringLiteral("input %1").arg(step.input);
        QVERIFY2(gauge.valueState() == step.state, qPrintable(where));
        if (std::isnan(step.value)) {
            QVERIFY2(std::isnan(gauge.value()) && std::isnan(gauge.rawValue()), qPrintable(where));
        } else {
            QVERIFY2(gauge.value() == step.value, qPrintable(where));
            QVERIFY2(gauge.rawValue() == step.input, qPrintable(where));
        }
    }
    QCOMPARE(gauge.property("valueState").template value<ValueState>(), ValueState::Valid);
    QCOMPARE(gauge.property("rawValue").toDouble(), 75.0);
}

// valueChanged() before valueStateChanged(), once per change, nothing for a repeated NaN or the same state and value()
template <typename Gauge>
void checkSignalOrder()
{
    using QtIndustrialWidgets::ValueState;
    Gauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setValue(50.0);

    QStringList events;
    QObject::connect(&gauge, &Gauge::valueChanged, &gauge,
                     [&events](double v) { events << QStringLiteral("value %1").arg(v); });
    QObject::connect(&gauge, &Gauge::valueStateChanged, &gauge,
                     [&events](ValueState st) { events << QStringLiteral("state %1").arg(static_cast<int>(st)); });

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(events, QStringList({QStringLiteral("value nan"), QStringLiteral("state 3")}));
    events.clear();
    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QVERIFY(events.isEmpty());

    gauge.setValue(150.0);
    QCOMPARE(events, QStringList({QStringLiteral("value 100"), QStringLiteral("state 2")}));
    events.clear();
    // Same value() and state: the readout changes, no signal
    gauge.setValue(160.0);
    QVERIFY(events.isEmpty());

    // The range change emits valueChanged as before #151, then the new state
    gauge.setRange(0.0, 200.0);
    QCOMPARE(events, QStringList({QStringLiteral("value 160"), QStringLiteral("state 0")}));
}

} // namespace ValueStateTest
