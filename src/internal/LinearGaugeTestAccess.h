/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Test hook of LinearGauge (#274). Internal: never installed.

#include <QtIndustrialWidgets/LinearGauge.h>
#include "internal/LinearGauge_p.h"

#include <vector>

namespace QtIndustrialWidgets {
namespace internal {

class LinearGaugeTestAccess
{
public:
    using DrawnScaleLabel = LinearGaugePrivate::DrawnScaleLabel;

    /// The scale labels drawn by the last render of the static scale, in increasing index order: the slot laid out
    /// (extent along the scale in widget coordinates), the box the layout keeps for the label, and its text
    static std::vector<DrawnScaleLabel> lastScaleLabels(const LinearGauge &gauge)
    {
        return gauge.d_ptr->m_lastScaleLabels;
    }

    /// The trough of the last render of the static scale (the scale runs along it), in widget coordinates
    static QRectF tubeRect(const LinearGauge &gauge) { return gauge.d_ptr->m_tubeRect; }
};

} // namespace internal
} // namespace QtIndustrialWidgets
