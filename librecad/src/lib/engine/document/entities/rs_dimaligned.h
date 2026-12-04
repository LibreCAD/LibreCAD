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

#ifndef RS_DIMALIGNED_H
#define RS_DIMALIGNED_H

#include "rs_dimension.h"
#include <cstddef>

/**
 * Holds the data that defines an aligned dimension entity.
 */ // fixme - sand - no assignment operator!
struct RS_DimAlignedData {
    /**
     * Default constructor
     */
    RS_DimAlignedData() = default;
    RS_DimAlignedData(const RS_DimAlignedData& other);
    /**
     * Constructor with initialisation.
     *
        * @para extensionPoint1 Definition point. Startpoint of the
     *         first extension line.
        * @para extensionPoint2 Definition point. Startpoint of the
     *         second extension line.
     */
    RS_DimAlignedData(const RS_Vector& extensionPoint1, const RS_Vector& extensionPoint2);

    /** Definition point. Startpoint of the first extension line. */
    RS_Vector extensionPoint1;
    /** Definition point. Startpoint of the second extension line. */
    RS_Vector extensionPoint2;
};

std::ostream& operator <<(std::ostream& os, const RS_DimAlignedData& dd);

/**
 * Class for aligned dimension entities.
 *
 * @author Andrew Mustun
 */
// fixme - sand - no assignment operator!
class RS_DimAligned : public RS_Dimension {
public:
    RS_DimAligned(RS_EntityContainer* parent, const RS_DimensionData& d, const RS_DimAlignedData& ed);
    RS_DimAligned(const RS_DimAligned& other);
    RS_Entity* clone() const override;
    // Callers may share these remaining units across an entire staging batch.
    // A failed staging call does not charge the budget: stop the batch on the
    // first refusal so repeated failed attempts cannot bypass the work bound.
    struct RetainedDimensionBudget {
        std::size_t dimensions = 65536;
        std::size_t nodes = 65536;
        std::size_t arrowVertices = 65536;
        std::size_t styleUnits = 1048576;
        std::size_t glyphNodes = 65536;
        std::size_t glyphTextUnits = 1048576;
        std::size_t glyphPreviewBytes = 8 * 1024 * 1024;
        std::size_t glyphLookupWork = 16 * 1024 * 1024;
    };

    /** Stage an isolated retained-cache XY translation without regeneration.
     * Exact RS_DimAligned and supported exact children only; explicit layers,
     * external handles, deleted/cyclic ancestors, unsupported math modes and
     * unrepresentable data refuse. Source ancestors must stay alive during the
     * call. Ordinary clone semantics clear transient selection/highlight flags.
     * Requires strict binary64 round-to-nearest. Addition residual is bounded by
     * 256 epsilons times the smallest root/primitive/arrow-anchor XY feature;
     * zero-size features require exact additions. Different children can merge
     * within that budget, so whole-display topology is not certified. Cached
     * line lengths, arrow vertices and stale stored bounds are retained.
     * The caller must transfer named styles and inherited resources separately.
     * Multiple MText labels share the dimension's retained-glyph budget; copied
     * style strings, cached nodes and built-in arrow vertices have explicit caps.
     */
    [[nodiscard]] std::unique_ptr<RS_DimAligned> cloneRetainedTranslated(const RS_Vector& offset) const;
    // Charge a shared budget only on success. The caller must stop on refusal.
    [[nodiscard]] std::unique_ptr<RS_DimAligned> cloneRetainedTranslated(
        const RS_Vector& offset, RetainedDimensionBudget& budget) const;

    /**	@return RS2::EntityDimAligned */
    RS2::EntityType rtti() const override {
        return RS2::EntityDimAligned;
    }

    /**
     * @return Copy of data that defines the aligned dimension.
     * @see getData()
     */
    const RS_DimAlignedData& getEData() const;
    RS_VectorSolutions getRefPoints() const override;
    QString getMeasuredLabel()  override;
    std::optional<double> getMeasuredValue() const override;
    const RS_Vector& getExtensionPoint1() const;
    const RS_Vector& getExtensionPoint2() const;
    void setExtensionPoint1(const RS_Vector& extensionPoint1);
    void setExtensionPoint2(const RS_Vector& extensionPoint2);
    /**
     * Recalculate the original Dimension Point to remove Dim oblique angle.
     * @author Rallaz
     */
    void updateDimPoint();
    void move(const RS_Vector& offset) override;
    void rotate(const RS_Vector& center, double angle) override;
    void rotate(const RS_Vector& center, const RS_Vector& angleVector) override;
    void scale(const RS_Vector& center, const RS_Vector& factor) override;
    void mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) override;
    bool hasEndpointsWithinWindow(const RS_Vector& v1, const RS_Vector& v2) const override;
    void stretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner, const RS_Vector& offset) override;
    void moveRef(const RS_Vector& ref, const RS_Vector& offset) override;
    friend std::ostream& operator<<(std::ostream& os, const RS_DimAligned& d);
    void getDimPoints(RS_Vector& dimP1, RS_Vector& dimP2) const;

private:
    friend class RS_DimLinear;
    [[nodiscard]] static std::unique_ptr<RS_Dimension> cloneRetainedTranslatedCommon(
        const RS_Dimension& source, const RS_Vector& offset, RetainedDimensionBudget& budget);
    RS_DimAligned(const RS_DimAligned& other, bool copyChildren);
protected:
    double doGetDistanceToPoint(const RS_Vector& coord, RS_Entity** entity, RS2::ResolveLevel level, double solidDist) const override;
private:
    /** Extended data. */
    RS_DimAlignedData m_dimAlignedData;
    void doUpdateDim() override;
};

#endif
