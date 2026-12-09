/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Test hook of CircularBargraph (#64). Internal: never installed.

#include <QtIndustrialWidgets/CircularBargraph.h>
#include "internal/CircularBargraph_p.h"

namespace QtIndustrialWidgets {
namespace internal {

class CircularBargraphTestAccess
{
public:
    /// The readout as the last paint laid it out
    static CircularBargraphReadout readout(const CircularBargraph &bargraph) { return bargraph.d_ptr->m_readout; }
};

} // namespace internal
} // namespace QtIndustrialWidgets
