/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Test hook of LedIndicator (#221, #223): the geometry of the last paint. Internal: never installed.

#include "internal/LedIndicator_p.h"

namespace QtIndustrialWidgets {
namespace internal {

class LedIndicatorTestAccess
{
public:
    /// Layout of the last paintEvent() (an empty one before the first)
    static LedLayout lastLayout(const LedIndicator &led) { return led.d_ptr->m_lastLayout; }
};

} // namespace internal
} // namespace QtIndustrialWidgets
