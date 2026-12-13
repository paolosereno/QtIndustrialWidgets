/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <QtCore/QString>
#include <QtGui/QFont>

QT_BEGIN_NAMESPACE
class QPaintDevice;
QT_END_NAMESPACE

namespace QtIndustrialWidgets {
namespace internal {

/**
 * \brief Size rule of the widgets whose text sizes come from their geometry (#51, rule (b)).
 *
 * The ratio between the effective pixel sizes (effectivePixelSize(): QFontInfo, so that fonts set
 * with setPixelSize(), whose pointSize() is -1, work too) of the widget font and of the application font, both at the
 * logical DPI of \a device, the widget (#227): a QWidget stores its font at its own DPI, the application font has
 * none, so measured as they are they would be compared at two DPIs. A widget with the application font gets exactly
 * 1.0 on any screen, so its texts keep their sizes. Non-positive sizes, or no device, give 1.0.
 */
double fontScale(const QFont &widgetFont, const QFont &applicationFont, const QPaintDevice *device);

/**
 * \brief Effective pixel size of a font at the logical DPI of \a device: QFontInfo of the font at that DPI when a font
 * is resolved, otherwise the requested size (pixelSize(), or pointSizeF() at that DPI); -1 when neither is known or
 * there is no device. Without any installed font (e.g. the configurations without fonts) QFontInfo gives -1.
 */
double effectivePixelSize(const QFont &font, const QPaintDevice *device);

/**
 * \brief \a font, for a text drawn on \a target at the logical DPI of \a widget (#282).
 *
 * A cache pixmap has the logical DPI of the primary screen, not that of the widget (#177): a point size drawn there
 * would have the pixel size of the primary screen, while the widget measures its layout at its own DPI. The point size
 * is scaled by the ratio of the two DPIs, so that the text has on \a target the pixel size it has on \a widget. A font
 * set in pixels, or two equal DPIs, give \a font as it is.
 */
QFont fontForTarget(const QFont &font, const QPaintDevice *widget, const QPaintDevice *target);

/// A geometry-derived pixel size scaled by fontScale(): \a px itself when \a scale is 1.0, otherwise
/// the nearest integer, at least 1.
int scalePixelSize(int px, double scale);

/// A geometry-derived point size scaled by fontScale().
double scalePointSize(double pt, double scale);

/// Ink of a text, in logical pixels from its baseline (negative above it).
struct TextInk {
    double top{0.0};
    double bottom{0.0};
};

/**
 * \brief Vertical extent of the pixels a text really draws at a device pixel ratio.
 *
 * Measured on a raster, since the font metrics do not tell: tightBoundingRect() goes up to 1 px past
 * the ink with DejaVu Sans, falls 1.0 px short of it on macOS (#37, cause not determined), and
 * without installed fonts is much larger than the box glyphs. A text without ink gives 0, 0.
 */
TextInk measureTextInk(const QString &text, const QFont &font, double dpr);

/// Ink of a text around the centre of its rectangle, in logical pixels (negative to the left of it and above it).
struct TextInkBox {
    double left{0.0};
    double top{0.0};
    double right{0.0};
    double bottom{0.0};
};

/**
 * \brief Pixels a text really draws in a width x height rectangle with Qt::AlignCenter, centred on a device pixel.
 *
 * In both directions, for the same reason as measureTextInk(), and at the antialiasing of a label. With the rectangle
 * on a device pixel the text is drawn as measured. A text without ink gives an empty box at the centre.
 */
TextInkBox measureCenteredTextInk(const QString &text, const QFont &font, double width, double height, double dpr);

} // namespace internal
} // namespace QtIndustrialWidgets
