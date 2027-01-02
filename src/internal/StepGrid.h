/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <cmath>

namespace QtIndustrialWidgets {
namespace internal {

// #244, #204: the value on the step grid nearest to \a proposed, which is already within [low, high], the interval the
// operator's input may reach (the limits, widened to a value outside them). The candidates are the grid points
// minimum + k·step inside that interval, computed in one go (never a sum of steps), and its two ends, which the keys
// and Home/End reach even off the grid; the nearest wins, a grid point on a tie with an end, the lower end on a tie
// between the ends, and between two grid points the one std::round() gives (half away from zero)
[[nodiscard]] inline double valueOnTheStep(double proposed, double minimum, double step, double low, double high)
{
    double best = proposed - low <= high - proposed ? low : high;
    constexpr double kEpsilon = 1e-9; // An end on a grid point counts as one
    const double first = std::ceil((low - minimum) / step - kEpsilon);
    const double last = std::floor((high - minimum) / step + kEpsilon);
    if (first <= last) {
        const double k = std::clamp(std::round((proposed - minimum) / step), first, last);
        const double grid = std::clamp(minimum + k * step, low, high);
        if (std::abs(grid - proposed) <= std::abs(best - proposed)) {
            best = grid;
        }
    }
    return best;
}

// #244: where a drag takes the value of IndustrialKnob (Continuous) and IndustrialSlider: valueOnTheStep(). From
// \a start off the grid (a value read back), the value stays at \a start until the candidate lies on the side the
// pointer moved to, so it never moves against the pointer
[[nodiscard]] inline double dragValueOnTheStep(double proposed, double start, double minimum, double step, double low,
                                               double high)
{
    if (proposed == start) {
        return start;
    }
    const double best = valueOnTheStep(proposed, minimum, step, low, high);
    if ((proposed > start && best < start) || (proposed < start && best > start)) {
        return start;
    }
    return best;
}

} // namespace internal
} // namespace QtIndustrialWidgets
