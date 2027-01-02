// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#pragma once

// #204 item 11: a value set by assistive technology (QAccessibleValueInterface::setCurrentValue()) goes to the step
// grid as the drag does (#244): the nearest of minimum + k·step inside the interval allowed and of the two ends of
// that interval, a grid point on a tie with an end. The rows of the tests of IndustrialKnob (Continuous) and
// IndustrialSlider, which have the same meaning for the value and for the setpoint.

#include <QtTest/QtTest>

namespace AccessibleStepCases {

inline void addRows()
{
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<double>("step");
    QTest::addColumn<double>("start"); // The value before, set by the application
    QTest::addColumn<double>("proposed");
    QTest::addColumn<double>("expected");
    QTest::newRow("43 goes up to 45") << 0.0 << 100.0 << 5.0 << 50.0 << 43.0 << 45.0;
    QTest::newRow("42 goes down to 40") << 0.0 << 100.0 << 5.0 << 50.0 << 42.0 << 40.0;
    // Between two grid points, std::round(), half away from zero, as the drag (#244)
    QTest::newRow("42.5, halfway, to 45") << 0.0 << 100.0 << 5.0 << 50.0 << 42.5 << 45.0;
    QTest::newRow("on the step, unchanged") << 0.0 << 100.0 << 5.0 << 50.0 << 60.0 << 60.0;
    // The end off the grid is nearer than the last grid point 95
    QTest::newRow("97 on 0-98 to the end") << 0.0 << 98.0 << 5.0 << 50.0 << 97.0 << 98.0;
    // The grid starts at the minimum: 3, 8, ..., 98
    QTest::newRow("10 on 3-100 to 8") << 3.0 << 100.0 << 5.0 << 48.0 << 10.0 << 8.0;
    // 98 and the end 100 are both 1 away: the grid point wins
    QTest::newRow("99 on 3-100, tie with the end, to 98") << 3.0 << 100.0 << 5.0 << 48.0 << 99.0 << 98.0;
    // A value off the grid (read back from a device) proposed again goes to the nearest point (decision 4 of #204)
    QTest::newRow("43 off the step proposed again, to 45") << 0.0 << 100.0 << 5.0 << 43.0 << 43.0 << 45.0;
    // ... unless it is an end of the interval
    QTest::newRow("the end 98 proposed again, unchanged") << 0.0 << 98.0 << 5.0 << 98.0 << 98.0 << 98.0;
}

} // namespace AccessibleStepCases
