/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <boost/multiprecision/cpp_int.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace LC_ScaledTolerance {

// A tolerance is a distance. Round its positive scaled value outward so
// rounding alone cannot exclude an error admitted before the similarity.
// Refuse overflow and underflow to zero without changing the input.
inline bool scaleToleranceOutward(double& tolerance, double scale) {
    if (scale == 1.0) return true;
    if (!std::isfinite(tolerance) || !(tolerance > 0.0) ||
        !std::isfinite(scale) || !(scale > 0.0)) return false;
    using Exact = boost::multiprecision::cpp_rational;
    const Exact product = Exact(tolerance) * Exact(scale);
    double scaled = product.convert_to<double>();
    if (!std::isfinite(scaled) || !(scaled > 0.0)) return false;
    if (Exact(scaled) < product)
        scaled = std::nextafter(scaled, std::numeric_limits<double>::infinity());
    if (!std::isfinite(scaled)) return false;
    tolerance = scaled;
    return true;
}

// Bound the represented XY rotation-vector matrix [[a,-b],[b,a]],
// with unchanged Z. This is nominal tolerance transport, not a bound on
// independently rounded transformed coordinates.
inline bool rotationToleranceOutward(double& tolerance, double a, double b) {
    if (!std::isfinite(tolerance) || !(tolerance > 0.0) ||
        !std::isfinite(a) || !std::isfinite(b)) return false;
    using Exact = boost::multiprecision::cpp_rational;
    const Exact x{a}, y{b};
    const Exact normSquared = x*x + y*y;
    // XY contraction still leaves Z unchanged.
    if (normSquared <= 1) return true;
    if constexpr (sizeof(double) != sizeof(std::uint64_t) ||
                  !std::numeric_limits<double>::is_iec559 ||
                  std::numeric_limits<double>::radix != 2) {
        return false;
    } else {
        const double one = 1.0;
        std::uint64_t oneBits = 0;
        std::memcpy(&oneBits, &one, sizeof one);
        if (oneBits != UINT64_C(0x3ff0000000000000)) return false;
        constexpr std::uint64_t lastFinite = UINT64_C(0x7fefffffffffffff);
        const auto asDouble = [](std::uint64_t bits) {
            double value;
            std::memcpy(&value, &bits, sizeof value);
            return value;
        };
        const Exact t{tolerance};
        const Exact targetSquared = t*t*normSquared;
        const auto encloses = [&](double value) {
            const Exact q{value};
            return q*q >= targetSquared;
        };
        if (!encloses(asDouble(lastFinite))) return false;
        std::uint64_t low = 1, high = lastFinite;
        while (low < high) {
            const auto middle = low + (high - low) / 2;
            if (encloses(asDouble(middle))) high = middle;
            else low = middle + 1;
        }
        tolerance = asDouble(low);
        return true;
    }
}

// Enclose the represented XY shear matrix [[1,k],[0,1]]. Its largest
// singular value is used only for nominal tolerance transport; this does not
// cover coordinate-rounding error in transformed geometry.
inline bool shearToleranceOutward(double& tolerance, double k) {
    if (!std::isfinite(tolerance) || !(tolerance > 0.0) || !std::isfinite(k)) return false;
    if (k == 0.0) return true;
    // Binary search positive finite binary64 encodings only when the runtime
    // layout has been verified. Unsupported layouts refuse without mutation.
    if constexpr (sizeof(double) != sizeof(std::uint64_t) ||
                  !std::numeric_limits<double>::is_iec559 ||
                  std::numeric_limits<double>::radix != 2) {
        return false;
    } else {
        const double one = 1.0;
        std::uint64_t oneBits = 0;
        std::memcpy(&oneBits, &one, sizeof one);
        if (oneBits != UINT64_C(0x3ff0000000000000)) return false;
        constexpr std::uint64_t lastFinite = UINT64_C(0x7fefffffffffffff);
        const auto asDouble = [](std::uint64_t bits) {
            double value;
            std::memcpy(&value, &bits, sizeof value);
            return value;
        };
        using Exact = boost::multiprecision::cpp_rational;
        const Exact t{tolerance}, shear{k};
        const Exact t2 = t * t, k2 = shear * shear;
        const Exact diagonal = t2 * (1 + k2);
        const Exact offDiagonalSquared = t2 * t2 * k2;
        const auto encloses = [&](double value) {
            const Exact q{value};
            const Exact q2 = q * q;
            return q2 >= diagonal && (q2 - t2) * (q2 - diagonal) >= offDiagonalSquared;
        };
        if (!encloses(asDouble(lastFinite))) return false;
        std::uint64_t low = 1, high = lastFinite;
        while (low < high) {
            const auto middle = low + (high - low) / 2;
            if (encloses(asDouble(middle))) high = middle;
            else low = middle + 1;
        }
        tolerance = asDouble(low);
        return true;
    }
}

} // namespace LC_ScaledTolerance
