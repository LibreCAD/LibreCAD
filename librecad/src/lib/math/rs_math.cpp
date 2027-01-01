/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License version 2 as published by the Free Software
** Foundation and appearing in the file gpl-2.0.txt included in the
** packaging of this file.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** This copyright notice MUST APPEAR in all copies of the script!
**
**********************************************************************/

#include "rs_math.h"

#include <QDebug>
#include <QRegularExpressionMatch>
#include <QString>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <muParser.h>
#include <boost/math/special_functions/ellint_2.hpp>
#include <boost/numeric/ublas/lu.hpp>

#undef max
#undef min

#include "rs.h"
#include "rs_debug.h"
#include "rs_vector.h"

#ifdef EMU_C99
#include "emu_c99.h"
#endif

namespace {
    constexpr double g_twoPi = M_PI * 2; //2*PI

    // Polynomial solvers reject non-finite coefficients rather than carrying
    // them into the algebra. A NaN or an infinity has no roots to report, and
    // in the complex branch of cubicSolver it reaches
    // std::pow(std::complex, 1./3) - which libstdc++ evaluates as
    // std::polar(std::abs(x), ...). std::abs of a non-finite complex is not
    // finite, and std::polar asserts a non-negative modulus, so the process
    // aborts where the standard library is built with _GLIBCXX_ASSERTIONS
    // instead of merely producing a non-finite root. See issue #2722.
    bool isFiniteCoefficients(const std::vector<double>& ce) {
        for (double c : ce) {
            if (!std::isfinite(c)) {
                return false;
            }
        }
        return true;
    }

    using ProjectiveVector = std::array<double, 3>;
    using ProjectiveMatrix = std::array<std::array<double, 3>, 3>;
    using CubicPolynomial = std::array<double, 4>;

    constexpr double projectiveMachineTolerance = 128.0 * std::numeric_limits<double>::epsilon();
    constexpr double projectiveRankTolerance = 1.0e-8;
    constexpr double projectiveRootTolerance = 1.0e-10;
    constexpr double projectiveResidualTolerance = 1.0e-8;

    double maxAbs(const ProjectiveVector& vector) {
        return std::max({std::abs(vector[0]), std::abs(vector[1]), std::abs(vector[2])});
    }

    double maxAbs(const ProjectiveMatrix& matrix) {
        double result = 0.0;
        for (const auto& row : matrix) {
            for (const double value : row) {
                result = std::max(result, std::abs(value));
            }
        }
        return result;
    }

    double maxAbs(const std::vector<double>& values) {
        double result = 0.0;
        for (const double value : values) {
            result = std::max(result, std::abs(value));
        }
        return result;
    }

    ProjectiveVector cross(const ProjectiveVector& lhs, const ProjectiveVector& rhs) {
        return {{
            lhs[1] * rhs[2] - lhs[2] * rhs[1],
            lhs[2] * rhs[0] - lhs[0] * rhs[2],
            lhs[0] * rhs[1] - lhs[1] * rhs[0]
        }};
    }

    double dot(const ProjectiveVector& lhs, const ProjectiveVector& rhs) {
        return lhs[0] * rhs[0] + lhs[1] * rhs[1] + lhs[2] * rhs[2];
    }

    CubicPolynomial polynomialSubtract(const CubicPolynomial& lhs, const CubicPolynomial& rhs) {
        CubicPolynomial result{};
        for (size_t i = 0; i < result.size(); ++i) {
            result[i] = lhs[i] - rhs[i];
        }
        return result;
    }

    CubicPolynomial polynomialMultiply(const CubicPolynomial& lhs, const CubicPolynomial& rhs) {
        CubicPolynomial result{};
        for (size_t i = 0; i < lhs.size(); ++i) {
            for (size_t j = 0; j < rhs.size() && i + j < result.size(); ++j) {
                result[i + j] += lhs[i] * rhs[j];
            }
        }
        return result;
    }

    CubicPolynomial polynomialDeterminant(const std::array<std::array<CubicPolynomial, 3>, 3>& matrix) {
        const auto term0 = polynomialMultiply(matrix[0][0],
                                               polynomialSubtract(polynomialMultiply(matrix[1][1], matrix[2][2]),
                                                                  polynomialMultiply(matrix[1][2], matrix[2][1])));
        const auto term1 = polynomialMultiply(matrix[0][1],
                                               polynomialSubtract(polynomialMultiply(matrix[1][0], matrix[2][2]),
                                                                  polynomialMultiply(matrix[1][2], matrix[2][0])));
        const auto term2 = polynomialMultiply(matrix[0][2],
                                               polynomialSubtract(polynomialMultiply(matrix[1][0], matrix[2][1]),
                                                                  polynomialMultiply(matrix[1][1], matrix[2][0])));
        CubicPolynomial result{};
        for (size_t i = 0; i < result.size(); ++i) {
            result[i] = term0[i] - term1[i] + term2[i];
        }
        return result;
    }

    ProjectiveMatrix conicMatrix(const std::vector<double>& coefficients) {
        return {{
            {{coefficients[0], 0.5 * coefficients[1], 0.5 * coefficients[3]}},
            {{0.5 * coefficients[1], coefficients[2], 0.5 * coefficients[4]}},
            {{0.5 * coefficients[3], 0.5 * coefficients[4], coefficients[5]}}
        }};
    }

    bool normalizeConicCoefficients(const std::vector<double>& coefficients,
                                    std::vector<double>& normalized) {
        const double scale = maxAbs(coefficients);
        if (!std::isfinite(scale) || scale == 0.0) {
            return false;
        }
        int exponent = 0;
        std::frexp(scale, &exponent);
        normalized = coefficients;
        for (double& coefficient : normalized) {
            coefficient = std::ldexp(coefficient, -exponent);
        }
        return true;
    }

    std::vector<double> translateConic(const std::vector<double>& coefficients,
                                       const double xOffset,
                                       const double yOffset) {
        const long double a = coefficients[0];
        const long double b = coefficients[1];
        const long double c = coefficients[2];
        const long double d = coefficients[3];
        const long double e = coefficients[4];
        const long double f = coefficients[5];
        const long double x = xOffset;
        const long double y = yOffset;
        return {
            static_cast<double>(a),
            static_cast<double>(b),
            static_cast<double>(c),
            static_cast<double>(2.0L * a * x + b * y + d),
            static_cast<double>(b * x + 2.0L * c * y + e),
            static_cast<double>(a * x * x + b * x * y + c * y * y
                                + d * x + e * y + f)
        };
    }

    std::vector<double> scaleConicCoordinates(const std::vector<double>& coefficients,
                                              const double coordinateScale) {
        return {
            coefficients[0] * coordinateScale * coordinateScale,
            coefficients[1] * coordinateScale * coordinateScale,
            coefficients[2] * coordinateScale * coordinateScale,
            coefficients[3] * coordinateScale,
            coefficients[4] * coordinateScale,
            coefficients[5]
        };
    }

    void appendCharacteristicScales(const std::vector<double>& coefficients,
                                    std::vector<double>& scales) {
        double quadraticScale = std::max({std::abs(coefficients[0]),
                                          std::abs(coefficients[1]),
                                          std::abs(coefficients[2])});
        double linearScale = std::max(std::abs(coefficients[3]),
                                      std::abs(coefficients[4]));
        double constantScale = std::abs(coefficients[5]);
        if (constantScale <= projectiveMachineTolerance
                             * std::max(quadraticScale, linearScale)) {
            constantScale = 0.0;
        }
        if (linearScale <= projectiveMachineTolerance
                           * std::max(quadraticScale, constantScale)) {
            linearScale = 0.0;
        }
        const auto append = [&scales](const double scale) {
            if (std::isfinite(scale) && scale > 0.0) {
                scales.push_back(scale);
            }
        };
        if (quadraticScale > 0.0) {
            if (constantScale > 0.0) {
                append(std::sqrt(constantScale / quadraticScale));
            }
            if (linearScale > 0.0) {
                append(linearScale / quadraticScale);
            }
        }
        if (linearScale > 0.0 && constantScale > 0.0) {
            append(constantScale / linearScale);
        }
    }

    double characteristicCoordinateScale(const std::vector<double>& first,
                                         const std::vector<double>& second) {
        std::vector<double> scales;
        appendCharacteristicScales(first, scales);
        appendCharacteristicScales(second, scales);
        if (scales.empty()) {
            return 1.0;
        }
        long double logarithmSum = 0.0L;
        for (const double scale : scales) {
            logarithmSum += std::log(static_cast<long double>(scale));
        }
        const long double logarithmicMean = logarithmSum / static_cast<long double>(scales.size());
        const long double scale = std::exp(logarithmicMean);
        if (!std::isfinite(scale)
            || scale < static_cast<long double>(std::numeric_limits<double>::min())
            || scale > static_cast<long double>(std::numeric_limits<double>::max())) {
            return 1.0;
        }
        return static_cast<double>(scale);
    }

    bool conicCenter(const std::vector<double>& coefficients,
                     ProjectiveVector& center) {
        const double a = coefficients[0];
        const double b = coefficients[1];
        const double c = coefficients[2];
        const double d = coefficients[3];
        const double e = coefficients[4];
        const long double determinant = 4.0L * a * c - static_cast<long double>(b) * b;
        const double quadraticScale = std::max({std::abs(a), std::abs(b), std::abs(c)});
        if (quadraticScale == 0.0) {
            return false;
        }
        if (std::abs(determinant) <= 1.0e-12L * quadraticScale * quadraticScale) {
            return false;
        }
        center = {{
            static_cast<double>((static_cast<long double>(b) * e - 2.0L * c * d) / determinant),
            static_cast<double>((static_cast<long double>(b) * d - 2.0L * a * e) / determinant),
            1.0
        }};
        return std::isfinite(center[0]) && std::isfinite(center[1])
               && std::hypot(center[0], center[1]) <= RS_MAXDOUBLE;
    }

    bool conicConditioningPoint(const std::vector<double>& coefficients,
                                ProjectiveVector& point) {
        if (conicCenter(coefficients, point)) {
            return true;
        }
        const double a = coefficients[0];
        const double b = coefficients[1];
        const double c = coefficients[2];
        const double d = coefficients[3];
        const double e = coefficients[4];
        const double quadraticScale = std::max({std::abs(a), std::abs(b), std::abs(c)});
        if (quadraticScale == 0.0) {
            return false;
        }
        const double average = 0.5 * (a + c);
        const double halfDifference = 0.5 * (a - c);
        const double halfCross = 0.5 * b;
        const double radius = std::hypot(halfDifference, halfCross);
        if (radius <= projectiveMachineTolerance * quadraticScale) {
            return false;
        }

        const double firstEigenvalue = average + radius;
        const double secondEigenvalue = average - radius;
        const double angle = 0.5 * std::atan2(halfCross, halfDifference);
        ProjectiveVector direction{{std::cos(angle), std::sin(angle), 0.0}};
        double eigenvalue = firstEigenvalue;
        if (std::abs(secondEigenvalue) > std::abs(firstEigenvalue)) {
            direction = {{-std::sin(angle), std::cos(angle), 0.0}};
            eigenvalue = secondEigenvalue;
        }
        if (std::abs(eigenvalue) <= projectiveMachineTolerance * quadraticScale) {
            return false;
        }

        const double rangeOffset = -(d * direction[0] + e * direction[1]) / (2.0 * eigenvalue);
        point = {{rangeOffset * direction[0], rangeOffset * direction[1], 1.0}};
        const auto conditioned = translateConic(coefficients, point[0], point[1]);
        const ProjectiveVector nullDirection{{-direction[1], direction[0], 0.0}};
        const double nullLinear = conditioned[3] * nullDirection[0]
                                  + conditioned[4] * nullDirection[1];
        const double linearScale = std::max(std::abs(conditioned[3]), std::abs(conditioned[4]));
        if (linearScale > 0.0
            && std::abs(nullLinear) > projectiveMachineTolerance * linearScale) {
            const double nullOffset = -conditioned[5] / nullLinear;
            point[0] += nullOffset * nullDirection[0];
            point[1] += nullOffset * nullDirection[1];
        }
        return std::isfinite(point[0]) && std::isfinite(point[1])
               && std::hypot(point[0], point[1]) <= RS_MAXDOUBLE;
    }

    CubicPolynomial pencilDeterminant(const ProjectiveMatrix& first,
                                      const ProjectiveMatrix& second) {
        std::array<std::array<CubicPolynomial, 3>, 3> pencil{};
        for (size_t row = 0; row < 3; ++row) {
            for (size_t column = 0; column < 3; ++column) {
                pencil[row][column] = {{first[row][column], second[row][column], 0.0, 0.0}};
            }
        }
        return polynomialDeterminant(pencil);
    }

    void appendUniqueRoot(std::vector<double>& roots, const double root) {
        if (!std::isfinite(root)) {
            return;
        }
        const double scale = std::max(1.0, std::abs(root));
        const bool duplicate = std::any_of(roots.cbegin(), roots.cend(),
                                            [root, scale](const double existing) {
                                                return std::abs(existing - root)
                                                <= projectiveRootTolerance * scale;
                                            });
        if (!duplicate) {
            roots.push_back(root);
        }
    }

    void solveRealQuadratic(const long double a, const long double b, const long double c,
                            std::vector<double>& roots) {
        const long double scale = std::max({std::abs(a), std::abs(b), std::abs(c)});
        if (scale == 0.0L) {
            return;
        }
        if (std::abs(a) <= projectiveMachineTolerance * scale) {
            if (std::abs(b) > projectiveMachineTolerance * scale) {
                appendUniqueRoot(roots, static_cast<double>(-c / b));
            }
            return;
        }
        long double discriminant = b * b - 4.0L * a * c;
        const long double discriminantScale = std::max(b * b, std::abs(4.0L * a * c));
        if (discriminant < -projectiveMachineTolerance * discriminantScale) {
            return;
        }
        if (discriminant < 0.0L) {
            discriminant = 0.0L;
        }
        if (discriminant == 0.0L) {
            appendUniqueRoot(roots, static_cast<double>(-b / (2.0L * a)));
            return;
        }
        const long double radical = std::sqrt(discriminant);
        const long double q = -0.5L * (b + std::copysign(radical, b));
        if (q == 0.0L) {
            appendUniqueRoot(roots, static_cast<double>((-b + radical) / (2.0L * a)));
            appendUniqueRoot(roots, static_cast<double>((-b - radical) / (2.0L * a)));
            return;
        }
        appendUniqueRoot(roots, static_cast<double>(q / a));
        appendUniqueRoot(roots, static_cast<double>(c / q));
    }

    std::vector<double> solveRealPolynomial(const CubicPolynomial& polynomial) {
        std::vector<double> roots;
        const double scale = std::max({std::abs(polynomial[0]), std::abs(polynomial[1]),
                                       std::abs(polynomial[2]), std::abs(polynomial[3])});
        if (!std::all_of(polynomial.cbegin(), polynomial.cend(),
                         [](const double value) { return std::isfinite(value); })) {
            return roots;
        }

        if (scale == 0.0) {
            return roots;
        }

        int degree = 3;
        while (degree > 0 && std::abs(polynomial[static_cast<size_t>(degree)])
               <= projectiveMachineTolerance * scale) {
            --degree;
        }
        if (degree == 0) {
            return roots;
        }
        if (degree == 1) {
            appendUniqueRoot(roots, -polynomial[0] / polynomial[1]);
            return roots;
        }
        if (degree == 2) {
            solveRealQuadratic(polynomial[2], polynomial[1], polynomial[0], roots);
            return roots;
        }

        const long double a = static_cast<long double>(polynomial[2]) / polynomial[3];
        const long double b = static_cast<long double>(polynomial[1]) / polynomial[3];
        const long double c = static_cast<long double>(polynomial[0]) / polynomial[3];
        const long double p = b - a * a / 3.0L;
        const long double q = 2.0L * a * a * a / 27.0L - a * b / 3.0L + c;
        const long double discriminant = q * q / 4.0L + p * p * p / 27.0L;
        const long double discriminantScale = std::max(q * q / 4.0L,
                                                       std::abs(p * p * p / 27.0L));
        if (discriminant > projectiveMachineTolerance * discriminantScale) {
            const long double radical = std::sqrt(discriminant);
            const long double u = std::cbrt(-q / 2.0L + radical);
            const long double v = std::cbrt(-q / 2.0L - radical);
            appendUniqueRoot(roots, static_cast<double>(u + v - a / 3.0L));
            return roots;
        }
        if (std::abs(p) <= projectiveMachineTolerance * std::max(std::abs(p), std::abs(q))) {
            appendUniqueRoot(roots, static_cast<double>(-a / 3.0L));
            return roots;
        }

        const long double radius = 2.0L * std::sqrt(std::max(0.0L, -p / 3.0L));
        if (radius == 0.0L) {
            appendUniqueRoot(roots, static_cast<double>(-a / 3.0L));
            return roots;
        }
        long double argument = (3.0L * q / (2.0L * p)) * std::sqrt(-3.0L / p);
        argument = std::max(-1.0L, std::min(1.0L, argument));
        const long double angle = std::acos(argument) / 3.0L;
        for (int index = 0; index < 3; ++index) {
            appendUniqueRoot(roots, static_cast<double>(radius * std::cos(angle
                                                                         - 2.0L * M_PI * index / 3.0L)
                                                         - a / 3.0L));
        }
        return roots;
    }

    double polishPolynomialRoot(const CubicPolynomial& polynomial, const double initialRoot) {
        long double root = initialRoot;
        for (size_t iteration = 0; iteration < 5; ++iteration) {
            const long double value = ((static_cast<long double>(polynomial[3]) * root
                                        + polynomial[2]) * root
                                       + polynomial[1]) * root
                                      + polynomial[0];
            const long double derivative = (3.0L * polynomial[3] * root
                                             + 2.0L * polynomial[2]) * root
                                            + polynomial[1];
            const long double derivativeScale = std::max({
                std::abs(3.0L * polynomial[3] * root * root),
                std::abs(2.0L * polynomial[2] * root),
                std::abs(static_cast<long double>(polynomial[1]))
            });
            if (!std::isfinite(value) || !std::isfinite(derivative)
                || derivativeScale == 0.0L
                || std::abs(derivative) <= projectiveMachineTolerance * derivativeScale) {
                break;
            }
            const long double step = value / derivative;
            if (!std::isfinite(step)) {
                break;
            }
            root -= step;
            if (std::abs(step) <= projectiveMachineTolerance * std::max(1.0L, std::abs(root))) {
                break;
            }
        }
        return std::isfinite(root) ? static_cast<double>(root) : initialRoot;
    }

    double projectiveDeterminant(const ProjectiveMatrix& matrix) {
        return matrix[0][0] * (matrix[1][1] * matrix[2][2] - matrix[1][2] * matrix[2][1])
               - matrix[0][1] * (matrix[1][0] * matrix[2][2] - matrix[1][2] * matrix[2][0])
               + matrix[0][2] * (matrix[1][0] * matrix[2][1] - matrix[1][1] * matrix[2][0]);
    }

    ProjectiveMatrix pencilMatrix(const ProjectiveMatrix& first,
                                  const ProjectiveMatrix& second,
                                  const double parameter) {
        ProjectiveMatrix result{};
        for (size_t row = 0; row < 3; ++row) {
            for (size_t column = 0; column < 3; ++column) {
                result[row][column] = first[row][column] + parameter * second[row][column];
            }
        }
        const double scale = maxAbs(result);
        if (std::isfinite(scale) && scale > 0.0) {
            for (auto& row : result) {
                for (double& value : row) {
                    value /= scale;
                }
            }
        }
        return result;
    }

    bool factorSingularConic(const ProjectiveMatrix& matrix,
                             std::array<ProjectiveVector, 2>& lines) {
        const std::array<ProjectiveVector, 3> rows = {{
            {{matrix[0][0], matrix[0][1], matrix[0][2]}},
            {{matrix[1][0], matrix[1][1], matrix[1][2]}},
            {{matrix[2][0], matrix[2][1], matrix[2][2]}}
        }};
        ProjectiveVector nullVector{};
        double nullScale = 0.0;
        for (size_t first = 0; first < rows.size(); ++first) {
            for (size_t second = first + 1; second < rows.size(); ++second) {
                const ProjectiveVector candidate = cross(rows[first], rows[second]);
                const double candidateScale = maxAbs(candidate);
                if (candidateScale > nullScale) {
                    nullScale = candidateScale;
                    nullVector = candidate;
                }
            }
        }
        const double matrixScale = maxAbs(matrix);
        if (nullScale <= projectiveRankTolerance * matrixScale) {
            // A tangent pencil can contain a rank-1 member, which is a double
            // line rather than two independent lines. Extract that line from
            // any non-zero diagonal pivot and return it twice.
            size_t diagonal = 0;
            for (size_t index = 1; index < 3; ++index) {
                if (std::abs(matrix[index][index]) > std::abs(matrix[diagonal][diagonal])) {
                    diagonal = index;
                }
            }
            const double diagonalScale = std::abs(matrix[diagonal][diagonal]);
            if (diagonalScale <= projectiveRankTolerance * matrixScale) {
                return false;
            }
            const double normalizer = std::sqrt(diagonalScale);
            ProjectiveVector line{};
            for (size_t index = 0; index < 3; ++index) {
                line[index] = matrix[diagonal][index] / normalizer;
            }
            const double lineScale = maxAbs(line);
            if (!std::isfinite(lineScale) || lineScale <= projectiveMachineTolerance) {
                return false;
            }
            for (double& value : line) {
                value /= lineScale;
            }
            lines = {{line, line}};
            return true;
        }
        for (double& value : nullVector) {
            value /= nullScale;
        }

        size_t pivot = 0;
        if (std::abs(nullVector[1]) > std::abs(nullVector[pivot])) {
            pivot = 1;
        }
        if (std::abs(nullVector[2]) > std::abs(nullVector[pivot])) {
            pivot = 2;
        }
        const size_t firstAxis = (pivot + 1) % 3;
        const size_t secondAxis = (pivot + 2) % 3;
        ProjectiveVector firstDirection{};
        ProjectiveVector secondDirection{};
        firstDirection[firstAxis] = 1.0;
        secondDirection[secondAxis] = 1.0;

        const auto matrixTimesFirst = ProjectiveVector{{
            matrix[0][0] * firstDirection[0] + matrix[0][1] * firstDirection[1] + matrix[0][2] * firstDirection[2],
            matrix[1][0] * firstDirection[0] + matrix[1][1] * firstDirection[1] + matrix[1][2] * firstDirection[2],
            matrix[2][0] * firstDirection[0] + matrix[2][1] * firstDirection[1] + matrix[2][2] * firstDirection[2]
        }};
        const auto matrixTimesSecond = ProjectiveVector{{
            matrix[0][0] * secondDirection[0] + matrix[0][1] * secondDirection[1] + matrix[0][2] * secondDirection[2],
            matrix[1][0] * secondDirection[0] + matrix[1][1] * secondDirection[1] + matrix[1][2] * secondDirection[2],
            matrix[2][0] * secondDirection[0] + matrix[2][1] * secondDirection[1] + matrix[2][2] * secondDirection[2]
        }};
        const double qa = dot(firstDirection, matrixTimesFirst);
        const double qb = dot(firstDirection, matrixTimesSecond);
        const double qc = dot(secondDirection, matrixTimesSecond);
        const double restrictedScale = std::max({std::abs(qa), std::abs(qb), std::abs(qc)});
        if (restrictedScale == 0.0) {
            return false;
        }
        const double discriminantScale = std::max(std::abs(qb * qb), std::abs(qa * qc));
        double discriminant = qb * qb - qa * qc;
        if (discriminant < -projectiveResidualTolerance * discriminantScale) {
            return false;
        }
        if (discriminant < 0.0) {
            discriminant = 0.0;
        }

        std::array<ProjectiveVector, 2> directions{};
        if (std::abs(qa) > projectiveMachineTolerance * restrictedScale
            && std::abs(qa) >= std::abs(qc)) {
            const double radical = std::sqrt(discriminant);
            const double firstRoot = (-qb + radical) / qa;
            const double secondRoot = (-qb - radical) / qa;
            directions[0] = {{firstRoot * firstDirection[0] + secondDirection[0],
                              firstRoot * firstDirection[1] + secondDirection[1],
                              firstRoot * firstDirection[2] + secondDirection[2]}};
            directions[1] = {{secondRoot * firstDirection[0] + secondDirection[0],
                              secondRoot * firstDirection[1] + secondDirection[1],
                              secondRoot * firstDirection[2] + secondDirection[2]}};
        }
        else if (std::abs(qc) > projectiveMachineTolerance * restrictedScale) {
            const double radical = std::sqrt(discriminant);
            const double firstRoot = (-qb + radical) / qc;
            const double secondRoot = (-qb - radical) / qc;
            directions[0] = {{firstDirection[0] + firstRoot * secondDirection[0],
                              firstDirection[1] + firstRoot * secondDirection[1],
                              firstDirection[2] + firstRoot * secondDirection[2]}};
            directions[1] = {{firstDirection[0] + secondRoot * secondDirection[0],
                              firstDirection[1] + secondRoot * secondDirection[1],
                              firstDirection[2] + secondRoot * secondDirection[2]}};
        }
        else if (std::abs(qb) > projectiveMachineTolerance * restrictedScale) {
            directions[0] = firstDirection;
            directions[1] = secondDirection;
        }
        else {
            return false;
        }

        for (size_t index = 0; index < lines.size(); ++index) {
            lines[index] = cross(nullVector, directions[index]);
            const double scale = maxAbs(lines[index]);
            if (scale <= projectiveMachineTolerance || !std::isfinite(scale)) {
                return false;
            }
            for (double& value : lines[index]) {
                value /= scale;
            }
        }
        return true;
    }

    double evaluateProjectiveConic(const ProjectiveMatrix& matrix,
                                   const ProjectiveVector& point) {
        ProjectiveVector transformed{};
        for (size_t row = 0; row < 3; ++row) {
            transformed[row] = matrix[row][0] * point[0]
                               + matrix[row][1] * point[1]
                               + matrix[row][2] * point[2];
        }
        return dot(point, transformed);
    }

    double projectiveResidualScale(const ProjectiveMatrix& matrix,
                                   const ProjectiveVector& point) {
        double scale = 0.0;
        for (size_t row = 0; row < 3; ++row) {
            for (size_t column = 0; column < 3; ++column) {
                scale += std::abs(matrix[row][column] * point[row] * point[column]);
            }
        }
        return std::max(1.0, scale);
    }

    bool verifyAffineCandidate(const std::vector<double>& coefficients,
                               const double x,
                               const double y) {
        const long double lx = x;
        const long double ly = y;
        const std::array<long double, 6> terms = {{
            static_cast<long double>(coefficients[0]) * lx * lx,
            static_cast<long double>(coefficients[1]) * lx * ly,
            static_cast<long double>(coefficients[2]) * ly * ly,
            static_cast<long double>(coefficients[3]) * lx,
            static_cast<long double>(coefficients[4]) * ly,
            static_cast<long double>(coefficients[5])
        }};
        long double value = 0.0L;
        long double scale = 0.0L;
        for (const long double term : terms) {
            value += term;
            scale += std::abs(term);
        }
        if (!std::isfinite(value) || !std::isfinite(scale)) {
            return false;
        }
        return std::abs(value) <= projectiveResidualTolerance * std::max(1.0L, scale);
    }

    bool refineProjectivePoint(const ProjectiveMatrix& first,
                               const ProjectiveMatrix& second,
                               ProjectiveVector& point) {
        if (point[2] == 0.0 || !std::isfinite(point[2])) {
            return false;
        }
        point[0] /= point[2];
        point[1] /= point[2];
        point[2] = 1.0;
        for (size_t iteration = 0; iteration < 5; ++iteration) {
            const double f0 = evaluateProjectiveConic(first, point);
            const double f1 = evaluateProjectiveConic(second, point);
            const double j00 = 2.0 * (first[0][0] * point[0] + first[0][1] * point[1] + first[0][2]);
            const double j01 = 2.0 * (first[1][0] * point[0] + first[1][1] * point[1] + first[1][2]);
            const double j10 = 2.0 * (second[0][0] * point[0] + second[0][1] * point[1] + second[0][2]);
            const double j11 = 2.0 * (second[1][0] * point[0] + second[1][1] * point[1] + second[1][2]);
            const double determinant = j00 * j11 - j01 * j10;
            const double jacobianScale = std::max({std::abs(j00 * j11), std::abs(j01 * j10), 1.0});
            if (!std::isfinite(f0) || !std::isfinite(f1)
                || std::abs(determinant) <= projectiveMachineTolerance * jacobianScale) {
                break;
            }
            const double dx = (-f0 * j11 + j01 * f1) / determinant;
            const double dy = (j10 * f0 - j00 * f1) / determinant;
            if (!std::isfinite(dx) || !std::isfinite(dy)) {
                break;
            }
            point[0] += dx;
            point[1] += dy;
            if (std::max(std::abs(dx), std::abs(dy)) <= RS_TOLERANCE) {
                break;
            }
        }
        const double firstResidual = std::abs(evaluateProjectiveConic(first, point));
        const double secondResidual = std::abs(evaluateProjectiveConic(second, point));
        return std::isfinite(point[0]) && std::isfinite(point[1])
               && std::hypot(point[0], point[1]) <= RS_MAXDOUBLE
               && firstResidual <= projectiveResidualTolerance * projectiveResidualScale(first, point)
               && secondResidual <= projectiveResidualTolerance * projectiveResidualScale(second, point);
    }

    void appendProjectiveCandidate(const ProjectiveMatrix& first,
                                   const ProjectiveMatrix& second,
                                   const ProjectiveVector& point,
                                   RS_VectorSolutions& result) {
        ProjectiveVector refined = point;
        if (!refineProjectivePoint(first, second, refined)) {
            return;
        }
        const RS_Vector candidate(refined[0], refined[1]);
        const double distanceScale = std::max({1.0, std::abs(candidate.x), std::abs(candidate.y)});
        const bool duplicate = std::any_of(result.cbegin(), result.cend(),
                                            [&candidate, distanceScale](const RS_Vector& existing) {
                                                return existing.distanceTo(candidate)
                                                       <= projectiveResidualTolerance * distanceScale;
                                            });
        if (!duplicate) {
            result.push_back(candidate);
        }
    }

    void appendLineConicCandidates(const ProjectiveVector& line,
                                   const ProjectiveMatrix& conic,
                                   const ProjectiveMatrix& otherConic,
                                   RS_VectorSolutions& result) {
        const double affineNormal = std::max(std::abs(line[0]), std::abs(line[1]));
        const double lineScale = maxAbs(line);
        if (affineNormal <= projectiveMachineTolerance * std::max(1.0, lineScale)) {
            return;
        }

        ProjectiveVector pointAtZero{};
        ProjectiveVector pointPerParameter{};
        if (std::abs(line[1]) >= std::abs(line[0])) {
            // x=t, y=(-a*t-c)/b
            pointAtZero = {{0.0, -line[2] / line[1], 1.0}};
            pointPerParameter = {{1.0, -line[0] / line[1], 0.0}};
        }
        else {
            // y=t, x=(-b*t-c)/a
            pointAtZero = {{-line[2] / line[0], 0.0, 1.0}};
            pointPerParameter = {{-line[1] / line[0], 1.0, 0.0}};
        }

        const double q2 = evaluateProjectiveConic(conic, pointPerParameter);
        const double q1 = 2.0 * dot(pointPerParameter, ProjectiveVector{{
            conic[0][0] * pointAtZero[0] + conic[0][1] * pointAtZero[1] + conic[0][2] * pointAtZero[2],
            conic[1][0] * pointAtZero[0] + conic[1][1] * pointAtZero[1] + conic[1][2] * pointAtZero[2],
            conic[2][0] * pointAtZero[0] + conic[2][1] * pointAtZero[1] + conic[2][2] * pointAtZero[2]
        }});
        const double q0 = evaluateProjectiveConic(conic, pointAtZero);
        std::vector<double> parameters;
        solveRealQuadratic(q2, q1, q0, parameters);
        for (const double parameter : parameters) {
            ProjectiveVector candidate = pointAtZero;
            for (size_t index = 0; index < 3; ++index) {
                candidate[index] += parameter * pointPerParameter[index];
            }
            appendProjectiveCandidate(conic, otherConic, candidate, result);
        }
    }

    void appendSingularMemberCandidates(const ProjectiveMatrix& singular,
                                        const ProjectiveMatrix& first,
                                        const ProjectiveMatrix& second,
                                        RS_VectorSolutions& result) {
        const double scale = maxAbs(singular);
        if (!std::isfinite(scale) || scale == 0.0) {
            return;
        }
        ProjectiveMatrix normalized = singular;
        for (auto& row : normalized) {
            for (double& value : row) {
                value /= scale;
            }
        }
        if (std::abs(projectiveDeterminant(normalized)) > projectiveRankTolerance) {
            return;
        }
        std::array<ProjectiveVector, 2> lines{};
        if (!factorSingularConic(normalized, lines)) {
            return;
        }
        const size_t initialSize = result.size();
        for (const auto& line : lines) {
            appendLineConicCandidates(line, first, second, result);
        }
        if (result.size() == initialSize) {
            for (const auto& line : lines) {
                appendLineConicCandidates(line, second, first, result);
            }
        }
    }

    void appendPencilCandidates(const ProjectiveMatrix& first,
                                const ProjectiveMatrix& second,
                                RS_VectorSolutions& result) {
        const CubicPolynomial determinant = pencilDeterminant(first, second);
        for (const double root : solveRealPolynomial(determinant)) {
            const double parameter = polishPolynomialRoot(determinant, root);
            appendSingularMemberCandidates(pencilMatrix(first, second, parameter),
                                           first, second, result);
        }

        // The affine parameterization C1 + lambda*C2 omits lambda=infinity.
        // Trying both endpoints also covers singular input conics directly.
        appendSingularMemberCandidates(first, first, second, result);
        appendSingularMemberCandidates(second, first, second, result);
    }

    const QRegularExpression REGEXP_UNIT(R"((?P<sign>^-?))" R"((?:(?:(?:(?P<degrees>\d+\.?\d*)(?:degree[s]?|deg|[Dd]|°)))" // DMS
        R"((?:(?P<minutes>\d+\.?\d*)(?:minute[s]?|min|[Mm]|'))?)" R"((?:(?P<seconds>\d+\.?\d*)(?:second[s]?|sec|[Ss]|"))?$)|)"
        R"((?:(?:(?P<meters>\d+\.?\d*)(?:meter[s]?|m(?![m])))?)" // Metric
        R"((?:(?P<centis>\d+\.?\d*)(?:centimeter[s]?|centi|cm))?)" R"((?:(?P<millis>\d+\.?\d*)(?:millimeter[s]?|mm))?$)|)"
        R"((?:(?:(?P<yards>\d+\.?\d*)(?:yards|yard|yd))?)" // Imperial
        R"((?:(?P<feet>\d+\.?\d*)(?:feet|foot|ft|'))?)" R"((?:(?P<inches>\d+\.?\d*)[-+]?)" R"((?:(?P<numer>\d+)\/(?P<denom>\d+))?)"
        // rational inches
        R"((?:inches|inch|in|"))?$)))");
}

/**
 * Rounds the given double to the closest int.
 */
int RS_Math::round(const double v) {
    return static_cast<int>(std::lrint(v));
}

double RS_Math::round(const double v, const double precision) {
    return std::abs(precision) > RS_TOLERANCE2 ? precision * std::llround(v / precision) : v;
}

/**
 * Save pow function
 */
double RS_Math::pow(const double x, const double y) {
    errno = 0;
    double ret = std::pow(x, y);
    if (errno == EDOM) {
        RS_DEBUG->print(RS_Debug::D_ERROR, "RS_Math::pow: EDOM in pow");
        ret = 0.0;
    }
    else if (errno == ERANGE) {
        RS_DEBUG->print(RS_Debug::D_WARNING, "RS_Math::pow: ERANGE in pow");
        ret = 0.0;
    }
    return ret;
}

/* pow of vector components */
RS_Vector RS_Math::pow(const RS_Vector& vp, const int y) {
    return {RS_Math::pow(vp.x, y), RS_Math::pow(vp.y, y)};
}

/**
 * Save equal function for real types
 */
bool RS_Math::equal(const double d1, const double d2, double tolerance) {
    return std::abs(d1 - d2) <= std::max({2. * ulp(d1), 2. * ulp(d2), tolerance});
}

bool RS_Math::notEqual(const double d1, const double d2, double tolerance) {
    return std::abs(d1 - d2) > std::max({2. * ulp(d1), 2. * ulp(d2), tolerance});
}

/**
 * Converts radians to degrees.
 */
// double RS_Math::rad2deg(double a) {
//     return 180. / M_PI * a;
// }

/**
 * Converts degrees to radians.
 */
// double RS_Math::deg2rad(double a) {
//     return M_PI / 180.0 * a;
// }

/**
 * Converts radians to gradians.
 */
double RS_Math::rad2gra(const double angle) {
    return 200. / M_PI * angle;
}

double RS_Math::gra2rad(const double angle) {
    return M_PI / 200. * angle;
}

double RS_Math::gra2deg(const double angle) {
    const double deg = 180 / 200. * angle;
    return deg;
}

/**
 * Finds greatest common divider using Euclid's algorithm.
 */
unsigned RS_Math::findGCD(const unsigned a, const unsigned b) {
    return std::gcd(a, b);
}

bool RS_Math::isAngleBetween(const double angleRad, double angle1, double angle2, const bool reversed) {
    if (reversed) {
        std::swap(angle1, angle2);
    }

    if (getAngleDifferenceU(angle2, angle1) < RS_TOLERANCE_ANGLE) {
        return true;
    }
    constexpr double tol = 0.5 * RS_TOLERANCE_ANGLE;
    const double diff0 = correctAngle(angle2 - angle1) + tol;

    return diff0 >= correctAngle(angleRad - angle1) || diff0 >= correctAngle(angle2 - angleRad);
}

/**
 * Corrects the given angle to the range of 0 to +PI*2.0.
 */
double RS_Math::correctAngle(const double angle) {
    return std::fmod(M_PI + std::remainder(angle - M_PI, g_twoPi), g_twoPi);
}

/**
 * returns amount of periods between given angles
 * @param angle1
 * @param angle2
 * @param reversed
 * @return 0 if angles are the same or not periodic, number of periods if angles are periodic
 */
int RS_Math::getPeriodsCount(double angle1, double angle2, const bool reversed) {
    if (reversed) {
        std::swap(angle1, angle2);
    }
    const double dif = std::abs(angle2 - angle1) + g_twoPi;
    const double remainder = std::remainder(dif, g_twoPi);
    int result = 0;
    if (remainder < RS_TOLERANCE_ANGLE) {
        result = dif / g_twoPi - 1;
    }
    return result;
}

/**
 * Corrects the given angle to the range of -PI to +PI.
 */
double RS_Math::correctAnglePlusMinusPi(const double angle) {
    return std::remainder(angle, g_twoPi);
}

/**
 * Returns the given angle as an Unsigned Angle in the range of 0 to +PI.
 */
double RS_Math::correctAngle0To2Pi(const double angle) {
    return std::abs(std::remainder(angle, g_twoPi));
}

double RS_Math::correctAngle0ToPi(const double angle) {
    return std::abs(std::remainder(angle, M_PI));
}

bool RS_Math::isSameInclineAngles(const double first, const double second, const double tolerance) {
    const double a1 = correctAngle0ToPi(first);
    const double a2 = correctAngle0ToPi(second);

    return equal(a1, a2, tolerance);
}

void RS_Math::calculateAngles(double& angle, double& complementary, double& supplementary, double& alt) {
    angle = correctAngle0To2Pi(angle);
    complementary = M_PI_2 - angle;
    supplementary = M_PI - angle;
    alt = M_PI + supplementary;
}

/**
 * @return The angle that needs to be added to a1 to reach a2.
 *         Always positive and less than 2*pi.
 */
double RS_Math::getAngleDifference(double angle1, double angle2, const bool reversed) {
    if (reversed) {
        std::swap(angle1, angle2);
    }
    return correctAngle(angle2 - angle1);
}

double RS_Math::getAngleDifferenceU(const double angle1, const double angle2) {
    return correctAngle0To2Pi(angle1 - angle2);
}

/**
* Makes a text constructed with the given angle readable. Used
* for dimension texts and for mirroring texts.
*
* @param angle
* @param readable true: make angle readable, false: unreadable
* @param corrected Will point to true if the given angle was
*   corrected, false otherwise.
*
 * @return The given angle or the given angle+PI, depending which on
 * is readable from the bottom or right.
 */
double RS_Math::makeAngleReadable(const double angle, const bool readable, bool* corrected) {
    double ret = correctAngle(angle);

    const bool cor = isAngleReadable(ret) ^ readable;

    // quadrant 1 & 4
    if (cor) {
        //        ret = angle;
        //    }
        // quadrant 2 & 3
        //    else {
        ret = correctAngle(angle + M_PI);
    }

    if (corrected != nullptr) {
        *corrected = cor;
    }

    return ret;
}

/**
 * @return true: if the given angle is in a range that is readable
 * for texts created with that angle.
 */
bool RS_Math::isAngleReadable(const double angle) {
    constexpr double tolerance = 0.001;
    if (angle > M_PI_2) {
        return std::abs(std::remainder(angle, g_twoPi)) < (M_PI_2 - tolerance);
    }
    return std::abs(std::remainder(angle, g_twoPi)) < (M_PI_2 + tolerance);
}

/**
 * @param angle1
 * @param angle2
 * @param tol Tolerance in rad.
 * @retval true The two angles point in the same direction.
 */
bool RS_Math::isSameDirection(const double angle1, const double angle2, const double tol) {
    return getAngleDifferenceU(angle1, angle2) < tol;
}

/**
 * Evaluates a mathematical expression and returns the result.
 * If an error occurred, the given default value 'def' will be returned.
 */
double RS_Math::eval(const QString& expression, const double defaultValue) {
    bool ok = false;
    const double res = RS_Math::eval(expression, &ok);

    if (!ok) {
        LC_ERR << "RS_Math::" << __func__ << '(' << expression << "): parser error";
        return defaultValue;
    }

    return res;
}

/**
 * Helper function for derationalize; convert one unit to base unit using
 * provided regex match, named group, conversion factor, and default value.
 */
double RS_Math::convertUnit(const QRegularExpressionMatch& match, const QString& name, const double factor, const double defaultValue) {
    if (!match.captured(name).isNull()) {
        LC_ERR << "name=" << name << ": " << match.captured(name);
    }
    const QString input = (!match.captured(name).isNull()) ? match.captured(name) : QString::number(defaultValue, 'g', 16);
    return input.toDouble() * factor;
}

/**
 * Convert a string containing rational numbers (fractions) and / or
 * various unit symbols into the current user unit (cm or inch).
 * Note: only the gui cares about units, so all matched symbols are used naively.
 */
QString RS_Math::derationalize(const QString& expression) {
    //RS_DEBUG->print(RS_Debug::D_DEBUGGING, "RS_Math::derationalize: expr = '%s'", expr.toLatin1().data());

    // a mixed number, with or without an inch mark: 1 1/2 is 1.5. The expression parser would
    // drop the space and read 11/2.
    static const QRegularExpression mixedNumber(
        R"(^\s*(-?)\s*(\d+)\s+(\d+)\s*/\s*(\d+)\s*(?:inches|inch|in|")?\s*$)");
    const QRegularExpressionMatch mixed = mixedNumber.match(expression);
    if (mixed.hasMatch()) {
        const double denominator = mixed.captured(4).toDouble();
        if (denominator != 0.) {
            const double value = mixed.captured(2).toDouble() + mixed.captured(3).toDouble() / denominator;
            return QString::number(mixed.captured(1).isEmpty() ? value : -value, 'g', 16);
        }
    }

    const QRegularExpressionMatch match = REGEXP_UNIT.match(expression);
    if (match.hasMatch()) {
        RS_DEBUG->print(RS_Debug::D_DEBUGGING, "RS_Math::derationalize: matches = '%s'",
                        match.capturedTexts().join(", ").toLatin1().data());
        double total = 0.0;
        const int sign = (match.captured("sign").isNull() || match.captured("sign").isEmpty()) ? 1 : -1;

        // convert_unit(<match obj ref>, <regex group name>, <unit->base conversion factor>, <default value>)
        total += convertUnit(match, "degrees", 1.0, 0.0);
        total += convertUnit(match, "minutes", 1 / 60.0, 0.0);
        total += convertUnit(match, "seconds", 1 / 3600.0, 0.0);
        total += convertUnit(match, "meters", 100.0, 0.0);
        total += convertUnit(match, "centis", 1.0, 0.0);
        total += convertUnit(match, "millis", 0.1, 0.0);
        total += convertUnit(match, "yards", 36.0, 0.0);
        total += convertUnit(match, "feet", 12.0, 0.0);
        total += convertUnit(match, "inches", 1.0, 0.0);
        total += convertUnit(match, "numer", 1.0, 0.0) / convertUnit(match, "denom", 1.0, 1.0);
        total *= sign;

        RS_DEBUG->print("RS_Math::derationalize: total = '%f'", total);
        return QString::number(total, 'g', 16);
    }
    return expression;
}

/**
 * Evaluates a mathematical expression and returns the result.
 * If an error occurred, ok will be set to false (if ok isn't NULL).
 */
double RS_Math::eval(const QString& expression, bool* ok) {
    bool okTmp = false;
    if (ok == nullptr) {
        ok = &okTmp;
    }
    double ret = 0.;
    if (expression.isEmpty()) {
        *ok = false;
        return ret;
    }

    const QString derationalized = derationalize(expression);
    //expr = normalizedUnitsExpression(expr);

    try {
        mu::Parser p;
#ifdef _UNICODE
        p.DefineConst(L"pi",M_PI);
        p.SetExpr(derationalized.toStdWString());
#else
        p.DefineConst("pi", M_PI); p.SetExpr(derationalized.toStdString());
#endif
        ret = p.Eval();
        *ok = true;
    }
    catch (mu::Parser::exception_type& e) {
        mu::console() << e.GetMsg() << std::endl;
        *ok = false;
    }
    catch (...) {
        LC_ERR << "MuParser error";
    }

    return ret;
}

/**
 * Converts a double into a string which is as short as possible
 *
 * @param value The double value
 * @param precision Precision e.g. a precision of 1 would mean that a
 *     value of 2.12030 will be converted to "2.1". 2.000 is always just "2").
 */
QString RS_Math::doubleToString(const double value, const double precision) {
    if (precision < RS_TOLERANCE) {
        RS_DEBUG->print(RS_Debug::D_ERROR, "RS_Math::doubleToString: invalid precision");
        return QString().setNum(value, precision);
    }

    const double num = RS_Math::round(value / precision) * precision;

    const QString exaStr = RS_Math::doubleToString(1. / precision, 10);
    const int dotPos = exaStr.indexOf('.');

    if (dotPos == -1) {
        //big numbers for the precision
        return QString().setNum(RS_Math::round(num));
    }
    //number of digits after the point
    const int digits = dotPos - 1;
    return RS_Math::doubleToString(num, digits);
}

/**
 * Converts a double into a string which is as short as possible.
 *
 * @param value The double value
 * @param precision Precision
 */
QString RS_Math::doubleToString(const double value, const int precision) {
    QString valStr;

    valStr.setNum(value, 'f', precision);

    if (valStr.contains('.')) {
        // Remove tailing point and zeros:
        //        valStr.replace(QRegularExpression("0*$"), "");
        //        valStr.replace(QRegularExpression(R"(\.$)"), "");
        //        while (valStr.at(valStr.length()-1)=='0') {
        //            valStr.truncate(valStr.length()-1);
        //        }

        if (valStr.at(valStr.length() - 1) == '.') {
            valStr.truncate(valStr.length() - 1);
        }
    }

    return valStr;
}

// fixme - remove tests to separate class
/**
 * Performs some testing for the math class.
 */
void RS_Math::test() {
    {
        std::cout << "testing quadratic solver" << std::endl;
        //equations x^2 + v[0] x + v[1] = 0
        const std::vector<std::vector<double>> eqns{{-1., -1.}, {-101., -1.}, {-1., -100.}, {2., 1.}, {-2., 1.}};
        //expected roots
        const std::vector<std::vector<double>> roots{
            {-0.6180339887498948, 1.6180339887498948},
            {-0.0099000196991084878, 101.009900019699108},
            {-9.5124921972503929, 10.5124921972503929},
            {-1.},
            {1.}
        };

        for (size_t i = 0; i < eqns.size(); i++) {
            std::cout << "Test quadratic solver, test case: x^2 + (" << eqns[i].front() << ") x + (" << eqns[i].back() << ") = 0" <<
                std::endl;
            auto sol = quadraticSolver(eqns[i]);
            assert(sol.size()==roots[i].size());
            if (sol.front() > sol.back()) {
                std::swap(sol[0], sol[1]);
            }
            auto expected = roots[i];
            if (expected.front() > expected.back()) {
                std::swap(expected[0], expected[1]);
            }
            for (size_t j = 0; j < sol.size(); j++) {
                const double x0 = sol[j];
                const double x1 = expected[j];
                const double prec = (x0 - x1) / (std::abs(x0 + x1) + RS_TOLERANCE2);
                std::cout << "root " << j << " : precision level = " << prec << std::endl;
                std::cout << std::setprecision(17) << "found: " << x0 << "\texpected: " << x1 << std::endl;
                assert(prec < RS_TOLERANCE);
            }
            std::cout << std::endl;
        }
    }
    /*QString s;
    double v;

    std::cout << "RS_Math::test: doubleToString:\n";

    v = 0.1;
    s = RS_Math::doubleToString(v, 0.1);
    assert(s=="0.1");
    s = RS_Math::doubleToString(v, 0.01);
    assert(s=="0.10");

    v = 0.01;
    s = RS_Math::doubleToString(v, 0.1);
    assert(s=="0.0");
    s = RS_Math::doubleToString(v, 0.01);
    assert(s=="0.01");
    s = RS_Math::doubleToString(v, 0.001);
    assert(s=="0.010");

    v = 0.001;
    s = RS_Math::doubleToString(v, 0.1);
    assert(s=="0.0");
    s = RS_Math::doubleToString(v, 0.01);
    assert(s=="0.00");
    s = RS_Math::doubleToString(v, 0.001);
    assert(s=="0.001");

    std::cout << "RS_Math::test: complete" << std::endl;*/
}

//Equation solvers

// quadratic, cubic, and quartic equation solver
// @ ce[] contains coefficient of the cubic equation:
// @ returns a vector contains real roots
//
// solvers assume arguments are valid, and there's no attempt to verify validity of the argument pointers
//
// @author Dongxu Li <dongxuli2011@gmail.com>
std::vector<double> RS_Math::quadraticSolver(const std::vector<double>& ce)
//quadratic solver for
// x^2 + ce[0] x + ce[1] =0
{
    std::vector<double> ans(0, 0.);
    if (ce.size() != 2) {
        return ans;
    }
    if (!isFiniteCoefficients(ce)) {
        return ans;
    }
    using LDouble = long double;
    const LDouble b = -0.5L * ce[0];
    const LDouble c = ce[1];
    // x^2 -2 b x + c=0
    // (x - b)^2 = b^2 - c
    // b^2 >= std::abs(c)
    // x = b \pm b sqrt(1. - c/(b^2))
    const LDouble b2 = b * b;
    const LDouble discriminant = b2 - c;
    const LDouble fc = std::abs(c);

    //TODO, fine tune to tolerance level
    constexpr LDouble TOL = 1e-24L;

    if (discriminant < 0.L) {
        //negative discriminant, no real root
        return ans;
    }

    //find the radical
    LDouble r;

    // given |p| >= |q|
    // sqrt(p^2 \pm q^2) = p sqrt(1 \pm q^2/p^2)
    if (b2 >= fc) {
        r = std::abs(b) * std::sqrt(1.L - c / b2);
    }
    else {
        // c is negative, because b2 - c is non-negative
        r = std::sqrt(fc) * std::sqrt(1.L + b2 / fc);
    }

    if (r >= TOL * std::abs(b)) {
        //two roots
        if (b >= 0.L) {
            //since both (b,r)>=0, avoid (b - r) loss of significance
            ans.push_back(b + r);
        }
        else {
            //since b<0, r>=0, avoid (b + r) loss of significance
            ans.push_back(b - r);
        }

        //Vieta's formulas for the second root
        ans.push_back(c / ans.front());
    }
    else {
        //multiple roots
        ans.push_back(b);
    }
    return ans;
}

std::vector<double> RS_Math::cubicSolver(const std::vector<double>& ce)
//cubic equation solver
// x^3 + ce[0] x^2 + ce[1] x + ce[2] = 0
{
    //    std::cout<<"x^3 + ("<<ce[0]<<")*x^2+("<<ce[1]<<")*x+("<<ce[2]<<")==0"<<std::endl;
    std::vector<double> ans;
    ans.reserve(3);
    if (ce.size() != 3) {
        return {};
    }
    if (!isFiniteCoefficients(ce)) {
        return {};
    }

    // depressed cubic, Tschirnhaus transformation, x= t - b/(3a)
    // t^3 + p t +q =0
    const double shift = (1. / 3) * ce[0];
    const double p = ce[1] - shift * ce[0];
    double q = ce[0] * ((2. / 27) * ce[0] * ce[0] - (1. / 3) * ce[1]) + ce[2];
    //Cardano's method,
    //	t=u+v
    //	u^3 + v^3 + ( 3 uv + p ) (u+v) + q =0
    //	select 3uv + p =0, then,
    //	u^3 + v^3 = -q
    //	u^3 v^3 = - p^3/27
    //	so, u^3 and v^3 are roots of equation,
    //	z^2 + q z - p^3/27 = 0
    //	and u^3,v^3 are,
    //		-q/2 \pm sqrt(q^2/4 + p^3/27)
    //	discriminant= q^2/4 + p^3/27
    //std::cout<<"p="<<p<<"\tq="<<q<<std::endl;
    const double discriminant = (1. / 27) * p * p * p + (1. / 4) * q * q;
    if (std::abs(p) < 1.0e-75) {
        // The depressed cubic is t^3 + q = 0, so the real root is cbrt(-q).
        // cbrt(q) returned the opposite root, and the early return skipped
        // the residual refinement used by the other branches.
        ans.push_back(std::cbrt(-q) - shift);
    }
    else if (!std::signbit(discriminant)) {
        const std::vector<double> ce2 = {{q, -1. / 27 * p * p * p}};
        const auto r = quadraticSolver(ce2);
        if (r.empty()) {
            //should not happen
            LC_ERR << __FILE__ << " : " << __func__ << " : line" << __LINE__ << " :cubicSolver()::Error cubicSolver(" << ce[0] << ' ' << ce[
                1] << ' ' << ce[2] << ")\n";
            return {};
        }

        double u;
        if (r.size() < 2) {
            // this check is needed, since in some conditions r[] may contain only one element and so the crash.. :(
            u = std::cbrt(r[0]);
        }
        else {
            u = std::signbit(q) ? std::cbrt(r[0]) : std::cbrt(r[1]);
        }

        //u=(q<=0)?pow(-0.5*q+sqrt(discriminant),1./3):-pow(0.5*q+sqrt(discriminant),1./3);
        const double v = (-1. / 3) * p / u;
        //std::cout<<"u="<<u<<"\tv="<<v<<std::endl;
        //std::cout<<"u^3="<<u*u*u<<"\tv^3="<<v*v*v<<std::endl;
        ans.push_back(u + v - shift);

        //        DEBUG_HEADER
        //        std::cout<<"cubic: one root: "<<ans[0]<<std::endl;
    }
    else {
        std::complex<double> u(q, 0), rt[3];
        u = std::pow(-0.5 * u - std::sqrt(0.25 * u * u + p * p * p / 27), 1. / 3);
        rt[0] = u - p / (3. * u) - shift;
        const std::complex<double> w(-0.5, std::sqrt(3.) / 2);
        rt[1] = u * w - p / (3. * u * w) - shift;
        rt[2] = u / w - p * w / (3. * u) - shift;
        //        DEBUG_HEADER
        //        std::cout<<"Roots:\n";
        //        std::cout<<rt[0]<<std::endl;
        //        std::cout<<rt[1]<<std::endl;
        //        std::cout<<rt[2]<<std::endl;
        ans.push_back(rt[0].real());
        ans.push_back(rt[1].real());
        ans.push_back(rt[2].real());
    }
    // newton-raphson
    for (double& x0 : ans) {
        double dx = 0.;
        for (size_t i = 0; i < 20; ++i) {
            const double f = ((x0 + ce[0]) * x0 + ce[1]) * x0 + ce[2];
            const double df = (3. * x0 + 2. * ce[0]) * x0 + ce[1];
            if (std::abs(df) > std::abs(f) + RS_TOLERANCE) {
                dx = f / df;
                x0 -= dx;
            }
            else {
                break;
            }
        }
    }

    return ans;
}

/** quartic solver
* x^4 + ce[0] x^3 + ce[1] x^2 + ce[2] x + ce[3] = 0
@ce, a vector of size 4 contains the coefficient in order
@return, a vector contains real roots
**/
std::vector<double> RS_Math::quarticSolver(const std::vector<double>& ce) {
    std::vector<double> ans(0, 0.);
    if (ce.size() != 4) {
        LC_ERR << "expected array size=4, got " << ce.size();
        return ans;
    }
    if (!isFiniteCoefficients(ce)) {
        return ans;
    }
    //LC_LOG<<"x^4+("<<ce[0]<<")*x^3+("<<ce[1]<<")*x^2+("<<ce[2]<<")*x+("<<ce[3]<<")==0";

    // x^4 + a x^3 + b x^2 +c x + d = 0
    // depressed quartic, x= t - a/4
    // t^4 + ( b - 3/8 a^2 ) t^2 + (c - a b/2 + a^3/8) t + d - a c /4 + a^2 b/16 - 3 a^4/256 =0
    // t^4 + p t^2 + q t + r =0
    // p= b - (3./8)*a*a;
    // q= c - 0.5*a*b+(1./8)*a*a*a;
    // r= d - 0.25*a*c+(1./16)*a*a*b-(3./256)*a^4
    const double shift = 0.25 * ce[0];
    const double shift2 = shift * shift;
    const double a2 = ce[0] * ce[0];
    const double p = ce[1] - (3. / 8) * a2;
    const double q = ce[2] + ce[0] * ((1. / 8) * a2 - 0.5 * ce[1]);
    const double r = ce[3] - shift * ce[2] + (ce[1] - 3. * shift2) * shift2;
    //LC_LOG<<"x^4+("<<p<<")*x^2+("<<q<<")*x+("<<r<<")==0";

    if (q * q <= 1.e-4 * RS_TOLERANCE * std::abs(p * r)) {
        // Biquadratic equations
        const double discriminant = 0.25 * p * p - r;
        if (discriminant < -1.e3 * RS_TOLERANCE) {
            //            DEBUG_HEADER
            //            std::cout<<"discriminant="<<discriminant<<"\tno root"<<std::endl;
            return ans;
        }
        double t2[2];
        t2[0] = -0.5 * p - sqrt(std::abs(discriminant));
        t2[1] = -p - t2[0];
        //        std::cout<<"t2[0]="<<t2[0]<<std::endl;
        //        std::cout<<"t2[1]="<<t2[1]<<std::endl;
        if (t2[1] >= 0.) {
            // two real roots
            ans.push_back(sqrt(t2[1]) - shift);
            ans.push_back(-sqrt(t2[1]) - shift);
        }
        if (t2[0] >= 0.) {
            // four real roots
            ans.push_back(sqrt(t2[0]) - shift);
            ans.push_back(-sqrt(t2[0]) - shift);
        }
        //        DEBUG_HEADER
        //        for(int i=0;i<ans.size();i++){
        //            std::cout<<"root x: "<<ans[i]<<std::endl;
        //        }
        return ans;
    }
    if (std::abs(r) < 1.0e-75) {
        std::vector<double> cubic(3, 0.);
        cubic[1] = p;
        cubic[2] = q;
        ans.push_back(0.);
        auto rr = cubicSolver(cubic);
        std::copy(rr.begin(), rr.end(), std::back_inserter(ans));
        for (size_t i = 0; i < ans.size(); i++) {
            ans[i] -= shift;
        }
        return ans;
    }
    // depressed quartic to two quadratic equations
    // t^4 + p t^2 + q t + r = ( t^2 + u t + v) ( t^2 - u t + w)
    // so,
    // 	p + u^2= w+v
    // 	q/u= w-v
    // 	r= wv
    // so,
    //  (p+u^2)^2 - (q/u)^2 = 4 r
    //  y=u^2,
    //  y^3 + 2 p y^2 + ( p^2 - 4 r) y - q^2 =0
    //
    std::vector<double> cubic(3, 0.);
    cubic[0] = 2. * p;
    cubic[1] = p * p - 4. * r;
    cubic[2] = -q * q;
    const auto r3 = cubicSolver(cubic);
    if (r3.empty()) {
        return {};
    }
    //std::cout<<"quartic_solver:: real roots from cubic: "<<ret<<std::endl;
    //for(unsigned int i=0; i<ret; i++)
    //   std::cout<<"cubic["<<i<<"]="<<cubic[i]<<" x= "<<croots[i]<<std::endl;
    //newton-raphson
    if (r3.size() == 1) {
        //one real root from cubic
        if (r3[0] < 0.) {
            //this should not happen
            DEBUG_HEADER
            qDebug() << "Quartic Error:: Found one real root for cubic, but negative\n";
            return ans;
        }
        const double sqrtz0 = sqrt(r3[0]);
        std::vector<double> ce2(2, 0.);
        ce2[0] = -sqrtz0;
        ce2[1] = 0.5 * (p + r3[0]) + 0.5 * q / sqrtz0;
        auto r1 = quadraticSolver(ce2);
        if (r1.size() == 0) {
            ce2[0] = sqrtz0;
            ce2[1] = 0.5 * (p + r3[0]) - 0.5 * q / sqrtz0;
            r1 = quadraticSolver(ce2);
        }
        for (auto& x : r1) {
            x -= shift;
        }
        return r1;
    }
    if (r3[0] > 0. && r3[1] > 0.) {
        const double sqrtz0 = sqrt(r3[0]);
        std::vector<double> ce2(2, 0.);
        ce2[0] = -sqrtz0;
        ce2[1] = 0.5 * (p + r3[0]) + 0.5 * q / sqrtz0;
        ans = quadraticSolver(ce2);
        ce2[0] = sqrtz0;
        ce2[1] = 0.5 * (p + r3[0]) - 0.5 * q / sqrtz0;
        auto r1 = quadraticSolver(ce2);
        std::copy(r1.begin(), r1.end(), std::back_inserter(ans));
        for (auto& x : ans) {
            x -= shift;
        }
    }
    // newton-raphson
    for (double& x0 : ans) {
        double dx = 0.;
        for (size_t i = 0; i < 20; ++i) {
            const double df = ((4. * x0 + 3. * ce[0]) * x0 + 2. * ce[1]) * x0 + ce[2];
            //			DEBUG_HEADER
            //			qDebug()<<"i="<<i<<"\tx0="<<x0<<"\tf="<<f<<"\tdf="<<df;
            if (std::abs(df) > RS_TOLERANCE2) {
                const double f = (((x0 + ce[0]) * x0 + ce[1]) * x0 + ce[2]) * x0 + ce[3];
                dx = f / df;
                x0 -= dx;
            }
            else {
                break;
            }
        }
    }

    return ans;
}

/** quartic solver
* ce[4] x^4 + ce[3] x^3 + ce[2] x^2 + ce[1] x + ce[0] = 0
@ce, a vector of size 5 contains the coefficient in order
@return, a vector contains real roots
*ToDo, need a robust algorithm to locate zero terms, better handling of tolerances
**/
std::vector<double> RS_Math::quarticSolverFull(const std::vector<double>& ce) {
    if (RS_DEBUG->getLevel() >= RS_Debug::D_INFORMATIONAL) {
        LC_LOG << ce[4] << "*y^4+(" << ce[3] << ")*y^3+(" << ce[2] << "*y^2+(" << ce[1] << ")*y+(" << ce[0] << ")==0";
    }

    std::vector<double> roots(0, 0.);
    if (ce.size() != 5) {
        return roots;
    }
    if (!isFiniteCoefficients(ce)) {
        return roots;
    }
    std::vector<double> ce2(4, 0.);

    if (std::abs(ce[4]) < 1.0e-14) {
        // this should not happen
        if (std::abs(ce[3]) < 1.0e-14) {
            // this should not happen
            if (std::abs(ce[2]) < 1.0e-14) {
                // this should not happen
                if (std::abs(ce[1]) > 1.0e-14) {
                    roots.push_back(-ce[0] / ce[1]);
                }
                else {
                    // can not determine y. this means overlapped, but overlap should have been detected before, therefore return empty set
                    return roots;
                }
            }
            else {
                ce2.resize(2);
                ce2[0] = ce[1] / ce[2];
                ce2[1] = ce[0] / ce[2];
                //std::cout<<"ce2[2]={ "<<ce2[0]<<' '<<ce2[1]<<" }\n";
                roots = RS_Math::quadraticSolver(ce2);
            }
        }
        else {
            ce2.resize(3);
            ce2[0] = ce[2] / ce[3];
            ce2[1] = ce[1] / ce[3];
            ce2[2] = ce[0] / ce[3];
            //std::cout<<"ce2[3]={ "<<ce2[0]<<' '<<ce2[1]<<' '<<ce2[2]<<" }\n";
            roots = RS_Math::cubicSolver(ce2);
        }
    }
    else {
        ce2[0] = ce[3] / ce[4];
        ce2[1] = ce[2] / ce[4];
        ce2[2] = ce[1] / ce[4];
        ce2[3] = ce[0] / ce[4];
        if (RS_DEBUG->getLevel() >= RS_Debug::D_INFORMATIONAL) {
            LC_LOG << "ce2[4]={ " << ce2[0] << ' ' << ce2[1] << ' ' << ce2[2] << ' ' << ce2[3] << " }";
        }
        if (std::abs(ce2[3]) <= RS_TOLERANCE15) {
            //constant term is zero, factor 0 out, solve a cubic equation
            ce2.resize(3);
            roots = RS_Math::cubicSolver(ce2);
            roots.push_back(0.);
        }
        else {
            roots = RS_Math::quarticSolver(ce2);
        }
    }
    return roots;
}

//linear Equation solver by Gauss-Jordan
/**
  * Solve linear equation set
  *@ mt holds the augmented matrix
  *@ sn holds the solution
  *@ return true, if the equation set has a unique solution, return false otherwise
  *
  *@Author: Dongxu Li
  */

bool RS_Math::linearSolver(const std::vector<std::vector<double>>& mt, std::vector<double>& sn) {
    //verify the matrix size
    const size_t mSize(mt.size()); //rows
    size_t aSize(mSize + 1); //columns of augmented matrix
    if (std::any_of(mt.begin(), mt.end(), [&aSize](const std::vector<double>& v)-> bool {
        return v.size() != aSize;
    })) {
        return false;
    }
    sn.resize(mSize); //to hold the solution
#if false
    boost::numeric::ublas::matrix<double> bm(mSize, mSize); boost::numeric::ublas::vector<double> bs(mSize); for (
        int i = 0; i < mSize; i++) {
        for (int j = 0; j < mSize; j++) {
            bm(i, j) = mt[i][j];
        }
        bs(i) = mt[i][mSize];
    }
    //solve the linear equation set by LU decomposition in boost ublas

    if (boost::numeric::ublas::lu_factorize<boost::numeric::ublas::matrix<double>>(bm)) {
        std::cout << __FILE__ << " : " << __func__ << " : line " << __LINE__ << std::endl;
        std::cout << " linear solver failed" << std::endl;
        //        RS_DEBUG->print(RS_Debug::D_WARNING, "linear solver failed");
        return false;
    } boost::numeric::ublas::triangular_matrix<double, boost::numeric::ublas::unit_lower> lm = boost::numeric::ublas::triangular_adaptor<
        boost::numeric::ublas::matrix<double>, boost::numeric::ublas::unit_lower>(bm); boost::numeric::ublas::triangular_matrix<
        double, boost::numeric::ublas::upper> um = boost::numeric::ublas::triangular_adaptor<
        boost::numeric::ublas::matrix<double>, boost::numeric::ublas::upper>(bm); ;
    boost::numeric::ublas::inplace_solve(lm, bs, boost::numeric::ublas::lower_tag()); boost::numeric::ublas::inplace_solve(
        um, bs, boost::numeric::ublas::upper_tag()); for (int i = 0; i < mSize; i++) {
        sn[i] = bs(i);
    }
    //    std::cout<<"dn="<<dn<<std::endl;
    //    data.center.set(-0.5*dn(1)/dn(0),-0.5*dn(3)/dn(2)); // center
    //    double d(1.+0.25*(dn(1)*dn(1)/dn(0)+dn(3)*dn(3)/dn(2)));
    //    if(std::abs(dn(0))<RS_TOLERANCE2
    //            ||std::abs(dn(2))<RS_TOLERANCE2
    //            ||d/dn(0)<RS_TOLERANCE2
    //            ||d/dn(2)<RS_TOLERANCE2
    //            ) {
    //        //ellipse not defined
    //        return false;
    //    }
    //    d=sqrt(d/dn(0));
    //    data.majorP.set(d,0.);
    //    data.ratio=sqrt(dn(0)/dn(2));
#else
    // solve the linear equation by Gauss-Jordan elimination
    std::vector<std::vector<double>> mt0(mt); //copy the matrix;
    for (size_t i = 0; i < mSize; ++i) {
        size_t imax(i);
        double cmax(std::abs(mt0[i][i]));
        for (size_t j = i + 1; j < mSize; ++j) {
            if (std::abs(mt0[j][i]) > cmax) {
                imax = j;
                cmax = std::abs(mt0[j][i]);
            }
        }

        // issue #1386: relax singular condition
        // TODO: switch to QR-decomposition based algorithms
        if (cmax < RS_TOLERANCE) {
            return false; //singular matrix
        }
        if (imax != i) {
            //move the line with largest absolute value at column i to row i, to avoid division by zero
            std::swap(mt0[i], mt0[imax]);
        }
        for (size_t k = i + 1; k <= mSize; ++k) {
            //normalize the i-th row
            mt0[i][k] /= mt0[i][i];
        }
        mt0[i][i] = 1.;
        for (size_t j = 0; j < mSize; ++j) {
            //Gauss-Jordan
            if (j != i) {
                double& a = mt0[j][i];
                for (size_t k = i + 1; k <= mSize; ++k) {
                    mt0[j][k] -= mt0[i][k] * a;
                }
                a = 0.;
            }
        }
        //output gauss-jordan results for debugging
        //		std::cout<<"========"<<i<<"==========\n";
        //		for(auto v0: mt0){
        //			for(auto v1:v0)
        //				std::cout<<v1<<'\t';
        //			std::cout<<std::endl;
        //		}
    }
    for (size_t i = 0; i < mSize; ++i) {
        sn[i] = mt0[i][mSize];
    }
#endif

    return true;
}

/**
 * wrapper of elliptic integral of the second type, Legendre form
 * @param k the elliptic modulus or eccentricity
 * @param phi elliptic angle, must be within range of [0, M_PI]
 *
 * @author: Dongxu Li
 */
double RS_Math::ellipticIntegral_2(const double k, const double phi) {
    const double a = std::remainder(phi - M_PI_2,M_PI);
    if (a > 0.) {
        return boost::math::ellint_2<double, double>(k, a);
    }
    return -boost::math::ellint_2<double, double>(k, std::abs(a));
}

/** solver quadratic simultaneous equations of set two **/
/* solve the following quadratic simultaneous equations,
  *  ma000 x^2 + ma011 y^2 - 1 =0
  * ma100 x^2 + 2 ma101 xy + ma111 y^2 + mb10 x + mb11 y +mc1 =0
  *
  *@m, a vector of size 8 contains coefficients in the strict order of:
  ma000 ma011 ma100 ma101 ma111 mb10 mb11 mc1
  * m[0] m[1] must be positive
  *@return a vector contains real roots
  */
RS_VectorSolutions RS_Math::simultaneousQuadraticSolver(const std::vector<double>& m) {
    if (m.size() != 8) {
        RS_VectorSolutions ret(0);
        return ret; // valid m should contain exact 8 elements
    }
    std::vector<double> c1(0, 0.);
    std::vector<std::vector<double>> m1(0, c1);
    c1.resize(6);
    c1[0] = m[0];
    c1[1] = 0.;
    c1[2] = m[1];
    c1[3] = 0.;
    c1[4] = 0.;
    c1[5] = -1.;
    m1.push_back(c1);
    c1[0] = m[2];
    c1[1] = 2. * m[3];
    c1[2] = m[4];
    c1[3] = m[5];
    c1[4] = m[6];
    c1[5] = m[7];
    m1.push_back(c1);

    return simultaneousQuadraticSolverFull(m1);
}

/**
 * Solve two full quadratic equations through the projective pencil of conics.
 *
 * Each affine equation is lifted to a homogeneous symmetric matrix C. The
 * singular members of C1 + lambda*C2 are found from the cubic determinant of
 * the pencil. A real singular member factors into two projective lines; the
 * intersections of those lines with C1 are then verified against both input
 * equations. This is an algebraic-geometric candidate path, not a replacement
 * for the specialised line and mixed quadratic solvers.
 */
RS_VectorSolutions RS_Math::simultaneousQuadraticSolverProjective(
    const std::vector<std::vector<double>>& m) {
    RS_VectorSolutions result;
    if (m.size() != 2 || m[0].size() != 6 || m[1].size() != 6
        || !isFiniteCoefficients(m[0]) || !isFiniteCoefficients(m[1])) {
        return result;
    }

    std::vector<double> normalizedFirst;
    std::vector<double> normalizedSecond;
    if (!normalizeConicCoefficients(m[0], normalizedFirst)
        || !normalizeConicCoefficients(m[1], normalizedSecond)) {
        return result;
    }
    const std::array<std::vector<double>, 2> normalized = {{normalizedFirst, normalizedSecond}};

    double xOffset = 0.0;
    double yOffset = 0.0;
    size_t centerCount = 0;
    for (const auto& coefficients : normalized) {
        ProjectiveVector center{};
        if (conicConditioningPoint(coefficients, center)) {
            xOffset += center[0];
            yOffset += center[1];
            ++centerCount;
        }
    }
    if (centerCount > 0) {
        xOffset /= static_cast<double>(centerCount);
        yOffset /= static_cast<double>(centerCount);
    }
    const std::vector<double> translatedFirst = translateConic(normalizedFirst, xOffset, yOffset);
    const std::vector<double> translatedSecond = translateConic(normalizedSecond, xOffset, yOffset);
    const double coordinateScale = characteristicCoordinateScale(translatedFirst, translatedSecond);
    const std::vector<double> conditionedFirst = scaleConicCoordinates(translatedFirst, coordinateScale);
    const std::vector<double> conditionedSecond = scaleConicCoordinates(translatedSecond, coordinateScale);
    if (!isFiniteCoefficients(conditionedFirst) || !isFiniteCoefficients(conditionedSecond)) {
        return result;
    }
    ProjectiveMatrix first = conicMatrix(conditionedFirst);
    ProjectiveMatrix second = conicMatrix(conditionedSecond);
    const auto normalize = [](ProjectiveMatrix& matrix) {
        const double scale = maxAbs(matrix);
        if (!std::isfinite(scale) || scale == 0.0) {
            return false;
        }
        for (auto& row : matrix) {
            for (double& value : row) {
                value /= scale;
            }
        }
        return true;
    };
    if (!normalize(first) || !normalize(second)) {
        return result;
    }

    RS_VectorSolutions conditionedResult;
    appendPencilCandidates(first, second, conditionedResult);
    if (conditionedResult.empty()) {
        appendPencilCandidates(second, first, conditionedResult);
    }
    for (const RS_Vector& point : conditionedResult) {
        const double x = std::fma(coordinateScale, point.x, xOffset);
        const double y = std::fma(coordinateScale, point.y, yOffset);
        if (std::isfinite(x) && std::isfinite(y)
            && verifyAffineCandidate(normalizedFirst, x, y)
            && verifyAffineCandidate(normalizedSecond, x, y)) {
            result.push_back(RS_Vector(x, y));
        }
    }
    return result;
}

/** solver quadratic simultaneous equations of a set of two **/
/* solve the following quadratic simultaneous equations,
  * ma000 x^2 + ma001 xy + ma011 y^2 + mb00 x + mb01 y + mc0 =0
  * ma100 x^2 + ma101 xy + ma111 y^2 + mb10 x + mb11 y + mc1 =0
  *
  *@m, a vector of size 2 each contains a vector of size 6 coefficients in the strict order of:
  ma000 ma001 ma011 mb00 mb01 mc0
  ma100 ma101 ma111 mb10 mb11 mc1
  *@return a RS_VectorSolutions contains real roots (x,y)
  */
RS_VectorSolutions RS_Math::simultaneousQuadraticSolverFull(const std::vector<std::vector<double>>& m) {
    RS_VectorSolutions ret;
    if (m.size() != 2) {
        return ret;
    }
    if (!isFiniteCoefficients(m[0]) || !isFiniteCoefficients(m[1])) {
        return ret;
    }
    if (m[0].size() == 3 || m[1].size() == 3) {
        return simultaneousQuadraticSolverMixed(m);
    }
    if (m[0].size() != 6 || m[1].size() != 6) {
        return ret;
    }
    const RS_VectorSolutions projective = simultaneousQuadraticSolverProjective(m);
    if (projective.size() >= 4) {
        return projective;
    }
    /** eliminate x, quartic equation of y **/
    auto& a = m[0][0];
    auto& b = m[0][1];
    auto& c = m[0][2];
    auto& d = m[0][3];
    auto& e = m[0][4];
    auto& f = m[0][5];

    auto& g = m[1][0];
    auto& h = m[1][1];
    auto& i = m[1][2];
    auto& j = m[1][3];
    auto& k = m[1][4];
    auto& l = m[1][5];
    /**
      Collect[Eliminate[{ a*x^2 + b*x*y+c*y^2+d*x+e*y+f==0,g*x^2+h*x*y+i*y^2+j*x+k*y+l==0},x],y]
      **/
    /*
     f^2 g^2 - d f g j + a f j^2 - 2 a f g l + (2 e f g^2 - d f g h - b f g j + 2 a f h j - 2 a f g k) y + (2 c f g^2 - b f g h + a f h^2 - 2 a f g i) y^2
 ==
 -(d^2 g l) + a d j l - a^2 l^2
+
 (d e g j - a e j^2 - d^2 g k + a d j k - 2 b d g l + 2 a e g l + a d h l + a b j l - 2 a^2 k l) y
+
 (-(e^2 g^2) + d e g h - d^2 g i + c d g j + b e g j - 2 a e h j + a d i j - a c j^2 - 2 b d g k + 2 a e g k + a d h k + a b j k - a^2 k^2 - b^2 g l + 2 a c g l + a b h l - 2 a^2 i l) y^2
 +
(-2 c e g^2 + c d g h + b e g h - a e h^2 - 2 b d g i + 2 a e g i + a d h i + b c g j - 2 a c h j + a b i j - b^2 g k + 2 a c g k + a b h k - 2 a^2 i k) y^3
+
 (-(c^2 g^2) + b c g h - a c h^2 - b^2 g i + 2 a c g i + a b h i - a^2 i^2) y^4


      */
    const double a2 = a * a;
    const double b2 = b * b;
    const double c2 = c * c;
    const double d2 = d * d;
    const double e2 = e * e;
    const double f2 = f * f;

    const double g2 = g * g;
    const double h2 = h * h;
    const double i2 = i * i;
    const double j2 = j * j;
    const double k2 = k * k;
    const double l2 = l * l;
    std::vector<double> qy(5, 0.);
    //y^4
    qy[4] = -c2 * g2 + b * c * g * h - a * c * h2 - b2 * g * i + 2. * a * c * g * i + a * b * h * i - a2 * i2;
    //y^3
    qy[3] = -2. * c * e * g2 + c * d * g * h + b * e * g * h - a * e * h2 - 2. * b * d * g * i + 2. * a * e * g * i + a * d * h * i + b * c
        * g * j - 2. * a * c * h * j + a * b * i * j - b2 * g * k + 2. * a * c * g * k + a * b * h * k - 2. * a2 * i * k;
    //y^2
    qy[2] = (-e2 * g2 + d * e * g * h - d2 * g * i + c * d * g * j + b * e * g * j - 2. * a * e * h * j + a * d * i * j - a * c * j2 - 2. *
        b * d * g * k + 2. * a * e * g * k + a * d * h * k + a * b * j * k - a2 * k2 - b2 * g * l + 2. * a * c * g * l + a * b * h * l - 2.
        * a2 * i * l) - (2. * c * f * g2 - b * f * g * h + a * f * h2 - 2. * a * f * g * i);
    //y
    qy[1] = (d * e * g * j - a * e * j2 - d2 * g * k + a * d * j * k - 2. * b * d * g * l + 2. * a * e * g * l + a * d * h * l + a * b * j *
        l - 2. * a2 * k * l) - (2. * e * f * g2 - d * f * g * h - b * f * g * j + 2. * a * f * h * j - 2. * a * f * g * k);
    //y^0
    qy[0] = -d2 * g * l + a * d * j * l - a2 * l2 - (f2 * g2 - d * f * g * j + a * f * j2 - 2. * a * f * g * l);
    if (RS_DEBUG->getLevel() >= RS_Debug::D_INFORMATIONAL) {
        DEBUG_HEADER
        std::cout << qy[4] << "*y^4 +(" << qy[3] << ")*y^3+(" << qy[2] << ")*y^2+(" << qy[1] << ")*y+(" << qy[0] << ")==0" << std::endl;
    }
    qy[0]=-d2*g*l + a*d*j*l - a2*l2
            - ( f2*g2 - d*f*g*j + a*f*j2 - 2.*a*f*g*l);
    // if(RS_DEBUG->getLevel()>=RS_Debug::D_INFORMATIONAL){
    //     DEBUG_HEADER
    //             std::cout<<qy[4]<<"*y^4 +("<<qy[3]<<")*y^3+("<<qy[2]<<")*y^2+("<<qy[1]<<")*y+("<<qy[0]<<")==0"<<std::endl;
    // }
    //quarticSolver
    const auto roots=quarticSolverFull(qy);
    // if(RS_DEBUG->getLevel()>=RS_Debug::D_INFORMATIONAL){
    //     std::cout<<"roots.size()= "<<roots.size()<<std::endl;
    // }

    if (roots.empty() ) { // no intersection found by the fallback
        return projective;
    }
    std::vector<double> ce(0, 0.);

    for(size_t i0=0;i0<roots.size();i0++){
        // if(RS_DEBUG->getLevel()>=RS_Debug::D_INFORMATIONAL){
        //     DEBUG_HEADER
        //             std::cout<<"y="<<roots[i0]<<std::endl;
        // }
        /*
          Collect[Eliminate[{ a*x^2 + b*x*y+c*y^2+d*x+e*y+f==0,g*x^2+h*x*y+i*y^2+j*x+k*y+l==0},x],y]
          */
        ce.resize(3);
        ce[0]=a;
        ce[1]=b*roots[i0]+d;
        ce[2]=c*roots[i0]*roots[i0]+e*roots[i0]+f;
        //    DEBUG_HEADER
        //                std::cout<<"("<<ce[0]<<")*x^2 + ("<<ce[1]<<")*x + ("<<ce[2]<<") == 0"<<std::endl;
        if(std::abs(ce[0])<1e-75 && std::abs(ce[1])<1e-75) {
            ce[0]=g;
            ce[1]=h*roots[i0]+j;
            ce[2]=i*roots[i0]*roots[i0]+k*roots[i0]+f;
            //            DEBUG_HEADER
            //            std::cout<<"("<<ce[0]<<")*x^2 + ("<<ce[1]<<")*x + ("<<ce[2]<<") == 0"<<std::endl;

        }
        if(std::abs(ce[0])<1e-75 && std::abs(ce[1])<1e-75) {
            continue;
        }

        if(std::abs(a)>1e-75){
            std::vector<double> ce2(2,0.);
            ce2[0]=ce[1]/ce[0];
            ce2[1]=ce[2]/ce[0];
            //                DEBUG_HEADER
            //                        std::cout<<"x^2 +("<<ce2[0]<<")*x+("<<ce2[1]<<")==0"<<std::endl;
            auto xRoots=quadraticSolver(ce2);
            for(size_t j0=0;j0<xRoots.size();j0++){
                //                DEBUG_HEADER
                //                std::cout<<"x="<<xRoots[j0]<<std::endl;
                RS_Vector vp(xRoots[j0],roots[i0]);
                if(simultaneousQuadraticVerify(m,vp)) {
                    ret.push_back(vp);
                }
            }
            continue;
        }
        RS_Vector vp(-ce[2]/ce[1],roots[i0]);
        if(simultaneousQuadraticVerify(m,vp)) {
            ret.push_back(vp);
        }
    }
    // if(RS_DEBUG->getLevel()>=RS_Debug::D_INFORMATIONAL){
    //     DEBUG_HEADER
    //             std::cout<<"ret="<<ret<<std::endl;
    // }

    // filtering
    RS_VectorSolutions filtered;
    std::copy_if(ret.begin(), ret.end(), std::back_inserter(filtered), [&filtered](const RS_Vector& vp) {
      return vp.valid
             && vp.magnitude() <= RS_MAXDOUBLE
             && (
                                                               filtered.empty()
                                                            || filtered.getClosestDistance(vp) >= RS_TOLERANCE  );

    });
    RS_VectorSolutions merged = projective;
    for (const RS_Vector& point : filtered) {
        if (merged.empty() || merged.getClosestDistance(point) >= RS_TOLERANCE) {
            merged.push_back(point);
            if (merged.size() == 4) {
                break;
            }
        }
    }
    return merged;
}

RS_VectorSolutions RS_Math::simultaneousQuadraticSolverMixed(const std::vector<std::vector<double> >& m)
{
    RS_VectorSolutions ret;
    auto p0=& (m[0]);
    auto p1=& (m[1]);
    if(p1->size()==3){
        std::swap(p0,p1);
    }
    if(p1->size()==3) {
        //linear
        std::vector<double> sn(2, 0.);
        std::vector<std::vector<double>> ce;
        ce.push_back(m[0]);
        ce.push_back(m[1]);
        ce[0][2] = -ce[0][2];
        ce[1][2] = -ce[1][2];
        if (RS_Math::linearSolver(ce, sn)) {
            ret.push_back(RS_Vector(sn[0], sn[1]));
        }
        return ret;
    }
    //    DEBUG_HEADER
    //    std::cout<<"p0: size="<<p0->size()<<"\n Solve[{("<< p0->at(0)<<")*x + ("<<p0->at(1)<<")*y + ("<<p0->at(2)<<")==0,";
    //    std::cout<<"("<< p1->at(0)<<")*x^2 + ("<<p1->at(1)<<")*x*y + ("<<p1->at(2)<<")*y^2 + ("<<p1->at(3)<<")*x +("<<p1->at(4)<<")*y+("
    //            <<p1->at(5)<<")==0},{x,y}]"<<std::endl;
    const double& a = p0->at(0);
    const double& b = p0->at(1);
    const double& c = p0->at(2);
    const double& d = p1->at(0);
    const double& e = p1->at(1);
    const double& f = p1->at(2);
    const double& g = p1->at(3);
    const double& h = p1->at(4);
    const double& i = p1->at(5);
    /**
      y (2 b c d-a c e)-a c g+c^2 d = y^2 (a^2 (-f)+a b e-b^2 d)+y (a b g-a^2 h)+a^2 (-i)
      */
    std::vector<double> ce(3, 0.);
    const double& a2 = a * a;
    const double& b2 = b * b;
    const double& c2 = c * c;
    ce[0] = -f * a2 + a * b * e - b2 * d;
    ce[1] = a * b * g - a2 * h - (2 * b * c * d - a * c * e);
    ce[2] = a * c * g - c2 * d - a2 * i;
    //    DEBUG_HEADER
    //    std::cout<<"("<<ce[0]<<") y^2 + ("<<ce[1]<<") y + ("<<ce[2]<<")==0"<<std::endl;
    std::vector<double> roots(0, 0.);
    if (std::abs(ce[1]) > RS_TOLERANCE15 && std::abs(ce[0] / ce[1]) < RS_TOLERANCE15) {
        roots.push_back(-ce[2] / ce[1]);
    }
    else {
        std::vector<double> ce2(2, 0.);
        ce2[0] = ce[1] / ce[0];
        ce2[1] = ce[2] / ce[0];
        roots = quadraticSolver(ce2);
    }
    //    for(size_t i=0;i<roots.size();i++){
    //    std::cout<<"x="<<roots.at(i)<<std::endl;
    //    }

    if (roots.size() == 0) {
        return RS_VectorSolutions();
    }
    for (size_t ri = 0; ri < roots.size(); ri++) {
        const double root = roots[ri];
        ret.push_back(RS_Vector(-(b * root + c) / a, root));
        //        std::cout<<ret.at(ret.size()-1).x<<", "<<ret.at(ret.size()-1).y<<std::endl;
    }
    return ret;
}

/** verify a solution for simultaneousQuadratic
  *@m the coefficient matrix
  *@v, a candidate to verify
  *@return true, for a valid solution
  **/
bool RS_Math::simultaneousQuadraticVerify(const std::vector<std::vector<double>>& m, RS_Vector& v) {
    const RS_Vector v0 = v;
    auto& a = m[0][0];
    auto& b = m[0][1];
    auto& c = m[0][2];
    auto& d = m[0][3];
    auto& e = m[0][4];
    auto& f = m[0][5];

    auto& g = m[1][0];
    auto& h = m[1][1];
    auto& i = m[1][2];
    auto& j = m[1][3];
    auto& k = m[1][4];
    auto& l = m[1][5];
    /**
      * tolerance test for bug#3606099
      * verifying the equations to floating point tolerance by terms
      */
    double sum0 = 0., sum1 = 0.;
    double f00 = 0., f01 = 0.;
    double amax0 = 0.;
    double amax1 = 0.;
    for (size_t i0 = 0; i0 < 20; ++i0) {
        const double& x = v.x;
        const double& y = v.y;
        const double x2 = x * x;
        const double y2 = y * y;
        const double terms0[12] = {a * x2, b * x * y, c * y2, d * x, e * y, f, g * x2, h * x * y, i * y2, j * x, k * y, l};
        amax0 = std::abs(terms0[0]);
        amax1 = std::abs(terms0[6]);
        double px = 2. * a * x + b * y + d;
        double py = b * x + 2. * c * y + e;
        sum0 = 0.;
        for (int ti = 0; ti < 6; ti++) {
            if (amax0 < std::abs(terms0[ti])) {
                amax0 = std::abs(terms0[ti]);
            }
            sum0 += terms0[ti];
        }
        std::vector<std::vector<double>> nrCe;
        nrCe.push_back(std::vector<double>{px, py, sum0});
        px = 2. * g * x + h * y + j;
        py = h * x + 2. * i * y + k;
        sum1 = 0.;
        for (int ti = 6; ti < 12; ti++) {
            if (amax1 < std::abs(terms0[ti])) {
                amax1 = std::abs(terms0[ti]);
            }
            sum1 += terms0[ti];
        }
        nrCe.push_back(std::vector<double>{px, py, sum1});
        std::vector<double> dn;
        const bool ret = linearSolver(nrCe, dn);
        //		DEBUG_HEADER
        //		qDebug()<<"i0="<<i0<<"\tf=("<<sum0<<','<<sum1<<")\tdn=("<<dn[0]<<","<<dn[1]<<")";
        if (i0 == 0) {
            f00 = sum0;
            f01 = sum1;
        }
        if (!ret) {
            break;
        }
        v -= RS_Vector(dn[0], dn[1]);
    }
    if (std::abs(sum0) > std::abs(f00) && std::abs(sum1) > std::abs(f01)) {
        v = v0;
        sum0 = f00;
        sum1 = f01;
    }

    //    DEBUG_HEADER
    //    std::cout<<"verifying: x="<<x<<"\ty="<<y<<std::endl;
    //    std::cout<<"0: maxterm: "<<amax0<<std::endl;
    //    std::cout<<"verifying: std::abs(a*x2 + b*x*y+c*y2+d*x+e*y+f)/maxterm="<<std::abs(sum0)/amax0<<" required to be smaller than "<<sqrt(6.)*sqrt(DBL_EPSILON)<<std::endl;
    //    std::cout<<"1: maxterm: "<<amax1<<std::endl;
    //    std::cout<<"verifying: std::abs(g*x2+h*x*y+i*y2+j*x+k*y+l)/maxterm="<< std::abs(sum1)/amax1<<std::endl;
    const double tols = 2. * sqrt(6.) * sqrt(DBL_EPSILON); //experimental tolerances to verify simultaneous quadratic

    return (amax0 <= tols || std::abs(sum0) / amax0 < tols) && (amax1 <= tols || std::abs(sum1) / amax1 < tols);
}
