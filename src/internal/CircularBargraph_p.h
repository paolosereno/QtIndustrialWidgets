// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "QtIndustrialWidgets/CircularBargraph.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QFont>

QT_BEGIN_NAMESPACE
class QTimer;
QT_END_NAMESPACE

namespace QtIndustrialWidgets {

// #64: one line of the readout as drawn, in logical px of the widget
struct CircularBargraphReadoutLine {
    QString text;     // may be empty: the triangle alone
    QFont font;       // the font it is drawn with
    QPointF origin;   // where drawText() starts the text (left end of the baseline)
    QRectF triangle;  // the Overrange / Underrange triangle; empty without one
};

// #64: the readout in the pod as the last paint laid it out
struct CircularBargraphReadout {
    bool visible{false};  // false: nothing drawn in the pod (a valid readout left out), or not painted yet
    QPointF podCentre;    // logical px
    double podRadius{0.0};
    double valuePt{0.0};  // point size of the value line
    double unitPt{0.0};   // point size of the unit line; 0 without a unit
    CircularBargraphReadoutLine value;
    CircularBargraphReadoutLine unit; // empty text: no unit
};

class CircularBargraphPrivate {
public:
    double m_rawValue{0.0};   // last input, unclamped (may be ±Inf / NaN)
    double m_value{0.0};      // m_rawValue clamped to the range, NaN when Invalid
    CircularBargraph::ValueState m_valueState{CircularBargraph::ValueState::Valid};
    double m_minimum{0.0};
    double m_maximum{100.0};
    int m_segmentCount{24};
    double m_startAngle{-135.0};
    double m_spanAngle{270.0};
    CircularBargraph::DisplayMode m_displayMode{CircularBargraph::DisplayMode::Bar};

    double m_warningThreshold{70.0};
    double m_errorThreshold{85.0};

    bool m_peakHoldEnabled{true};
    int m_peakHoldTimeMs{1200};
    double m_peakDecayRate{25.0};
    double m_peakValue{0.0};

    bool m_digitalDisplayVisible{true};
    // Logical DPI of the last minimumSizeHint() with the digital display on (0: none since the last updateGeometry())
    mutable double m_minimumDpi{0.0};
    int m_precision{1};
    QString m_unit{QStringLiteral("%")};

    // Global color styling
    QColor m_normalColor{QColor(46, 204, 113)};   // Vivid Emerald Green
    QColor m_warningColor{QColor(254, 211, 48)};  // Amber Yellow
    QColor m_errorColor{QColor(235, 59, 90)};     // Danger Red
    QColor m_peakColor{QColor(255, 255, 255)};    // Bright White Peak
    QColor m_ghostColor{QColor(38, 43, 53)};      // Unlit LED segment
    QColor m_dialColor{QColor(24, 28, 36)};       // Deep Slate Chassis
    QColor m_textColor{QColor(245, 246, 250)};    // Crisp Text

    QElapsedTimer m_peakHoldTimer;
    QTimer *m_decayTimer{nullptr};
    // Time of the last decay step on the m_peakHoldTimer clock (ms since the peak was set).
    // Decay starts at max(end of hold, value drop), so the first step never covers the hold.
    qint64 m_lastDecayMs{0};

    QTimer *m_blinkTimer{nullptr};
    bool m_blinkOn{true};

    // The readout as the last paint laid it out (test hook)
    CircularBargraphReadout m_readout;

    struct Changes {
        bool value{false};
        bool state{false};
    };
    // Recomputes state, value and peak from m_rawValue and the range. Emits nothing.
    Changes applyInput();
    void updatePeak(double newValue, bool leavingInvalid);
    void updatePeakDecay(CircularBargraph *q);
};

} // namespace QtIndustrialWidgets
