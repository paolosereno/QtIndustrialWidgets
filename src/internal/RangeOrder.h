/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

namespace QtIndustrialWidgets {
namespace internal {

// #204: setMinimum() and setMaximum() independent of the order of the calls, as in QAbstractSlider. The widgets need
// minimum < maximum, so a minimum at or above the maximum moves the maximum and a maximum at or below the minimum moves
// the minimum, both keeping the span in force: setMinimum(200) on 0-100 gives 200-300, setMaximum(-50) gives -150 to
// -50. The range goes to setRange(), which keeps ignoring a range that is not finite or has minimum >= maximum (a span
// lost to rounding, as setMinimum(1e308) on 0-100): such a call changes nothing, as before. A NaN compares false and
// goes through unmoved, to be ignored there
struct Range {
    double minimum;
    double maximum;
};

[[nodiscard]] inline Range rangeWithMinimum(double minimum, double oldMinimum, double oldMaximum)
{
    if (minimum >= oldMaximum) {
        return {minimum, minimum + (oldMaximum - oldMinimum)};
    }
    return {minimum, oldMaximum};
}

[[nodiscard]] inline Range rangeWithMaximum(double maximum, double oldMinimum, double oldMaximum)
{
    if (maximum <= oldMinimum) {
        return {maximum - (oldMaximum - oldMinimum), maximum};
    }
    return {oldMinimum, maximum};
}

} // namespace internal
} // namespace QtIndustrialWidgets
