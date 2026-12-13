/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2025 LibreCAD.org
 * Copyright (C) 2025 sand1024
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 * ********************************************************************************
 */

#ifndef LC_CopyUtils_H
#define LC_CopyUtils_H

#include <QList>

#include "rs_vector.h"

struct LC_DocumentModificationBatch;
class RS_Block;
class RS_Graphic;
class RS_Entity;

namespace LC_CopyUtils {
    /**
    * Holds the data needed for pasting.
    */
    struct RS_PasteData {
        RS_PasteData(const RS_Vector& insertionPoint, double factor, double angle);
        explicit RS_PasteData(const RS_Vector& point):insertionPoint{point}{}
        //! Insertion point.
        RS_Vector insertionPoint;
        //! Scale factor.
        double factor = 1.;
        //! Rotation angle.
        double angle = 0.;
    };
    RS_Vector getInterGraphicsScaleFactor(double userFactor, const RS_Graphic *source, const RS_Graphic* destination);
    /// Copies definitions, including redefined built-ins, into a new drawing without source record identities.
    void copyLineTypesForExport(const RS_Graphic& source, RS_Graphic& target);
    /** Returns source identities whose copies actually reached the clipboard. */
    QList<RS_Entity*> copy(const RS_Vector& ref, QList<RS_Entity*>& entities, const RS_Graphic* graphic);
    void paste(const RS_PasteData& data, RS_Graphic* graphic, LC_DocumentModificationBatch& ctx);
    /**
     * Puts the entity and its owned descendants on the graphic's layers of the same names, adding missing ones.
     * The children of an INSERT are left as they are: the caller rebuilds them with update() once the insert
     * and its block are in the graphic.
     * @param source The graphic entity's (and its descendants') layer pointers were copied from. Used to tell a
     *   live layer pointer from one that source has since deleted (RS_Graphic::removeLayer() does not sweep every
     *   descendant of a nested INSERT), which is cleared and never dereferenced.
     */
    void doCopyEntityLayer(RS_Entity* entity, RS_Graphic* graphic, RS_Graphic* source);
    /**
     * Copies the block, and the blocks it inserts, into the graphic unless it has one of the same name,
     * and clears the given RS_Entity::DwgProvenance bits of each copy.
     */
    void doCopyBlock(const RS_Block* block, RS_Graphic* graphic, unsigned provenance);
}

#endif
