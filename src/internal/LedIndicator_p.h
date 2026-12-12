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

// Geometry of a LedIndicator with a label (#221, #223, docs/widgets.md): from the left, the margin, the lamp, the spacing,
// the label, the margin. minimumSizeHint() and paintEvent() use the same constants.
inline constexpr double kLedMargin = 2.0;        ///< Between the drawing and the widget edges
inline constexpr double kLedLabelSpacing = 8.0;  ///< Between the lamp and the label
inline constexpr double kLedPreferredLamp = 28.0; ///< Lamp of sizeHint()
inline constexpr double kLedMaximumLamp = 36.0;  ///< Largest lamp
inline constexpr int kLedMinimumSide = 16;       ///< Minimum width and height without a label (and minimum height with one)
inline constexpr double kLedMinimumLamp = kLedMinimumSide - 2.0 * kLedMargin; ///< Smallest lamp, as at 16x16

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
    // Logical DPI of the last minimumSizeHint() with a label (0: none since): the paint tells the layout when the
    // screen changes it, since the text, and so the minimum, follow it (#221)
    double m_minimumDpi{0.0};
};

} // namespace QtIndustrialWidgets
