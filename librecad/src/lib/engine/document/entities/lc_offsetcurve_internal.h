/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "lc_scaledtolerance.h"

namespace LC_OffsetCurveDetail {

// Kept for existing offset callers; the arithmetic is shared with splines.
using LC_ScaledTolerance::scaleToleranceOutward;

} // namespace LC_OffsetCurveDetail
