// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#pragma once

// #204 item 1: setPrecision() clamps a negative precision to 0 before it compares it with the current one, so a call
// that leaves the precision as it is changes nothing: no appearanceChanged(), and no new minimum asked of the layout.
// Used by the tests of IndustrialKnob, RadialGauge and LinearGauge.

#include "ScreenChangeTestUtils.h"

#include <QtCore/QCoreApplication>
#include <QtTest/QSignalSpy>
#include <QtTest/QtTest>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QWidget>

namespace PrecisionTest {

// A widget of type W in a layout, shown, with precision 0: setPrecision(-1) emits nothing and posts no layout request;
// setPrecision(2) emits appearanceChanged() once, and, if \a minimumFollows, asks the layout for a new minimum (the
// check that the layout requests are seen at all). Reports failures through QtTest
template <class W>
void checkNegativePrecisionAtZero(bool minimumFollows)
{
    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    auto *widget = new W(&parent);
    layout->addWidget(widget);
    widget->setPrecision(0);
    parent.show();
    QVERIFY(QTest::qWaitForWindowExposed(&parent));
    QCoreApplication::sendPostedEvents();

    ScreenChange::LayoutRequests requests;
    parent.installEventFilter(&requests);
    QSignalSpy appearance(widget, &W::appearanceChanged);

    widget->setPrecision(-1);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(widget->precision(), 0);
    QCOMPARE(appearance.count(), 0);
    QCOMPARE(requests.count, 0);

    widget->setPrecision(2);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(widget->precision(), 2);
    QCOMPARE(appearance.count(), 1);
    if (minimumFollows) {
        QVERIFY(requests.count > 0);
    }
    parent.removeEventFilter(&requests);
}

} // namespace PrecisionTest
