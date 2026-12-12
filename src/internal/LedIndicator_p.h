/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Private state of LedIndicator (d-pointer). Internal: never installed.

#include <QtIndustrialWidgets/LedIndicator.h>

#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtGui/QColor>

namespace QtIndustrialWidgets {
namespace internal {

/// Geometry of the last paint of a LedIndicator, for its tests (#221, #223).
struct LedLayout {
    QRectF lamp;         ///< The lamp: bezel, recess and lens (without the glow halo)
    QRectF labelBox;     ///< The line box of the label as drawn (advance × line height); empty without a label
    QPointF labelOrigin; ///< Start of the baseline of the label
};

} // namespace internal

class LedIndicatorPrivate {
public:
    bool m_on{true};
    bool m_blinking{false};
    bool m_blinkState{true};
    int m_blinkRateMs{500};

    QColor m_onColor{QColor(46, 204, 113)};
    QColor m_offColor{QColor(15, 60, 35)};
    QColor m_bezelColor{QColor(60, 70, 85)};
    bool m_bezelVisible{true};
    bool m_glowEffect{true};
    LedIndicator::LedShape m_shape{LedIndicator::LedShape::Circular};
    QString m_labelText;
    QColor m_textColor; // invalid: follow QPalette::WindowText
    bool m_clickable{false};

    QTimer m_blinkTimer;

    internal::LedLayout m_lastLayout; // geometry of the last paintEvent(), for the tests
};

} // namespace QtIndustrialWidgets
