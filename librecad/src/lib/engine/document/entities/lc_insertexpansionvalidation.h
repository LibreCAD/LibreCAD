/*
 * This file is part of LibreCAD.
 * Copyright (C) 2026 LibreCAD.org
 * Distributed under the GNU General Public License, version 2 or later.
 */
#ifndef LC_INSERTEXPANSIONVALIDATION_H
#define LC_INSERTEXPANSIONVALIDATION_H

class RS_Entity;
struct LC_InsertTransform;
struct LC_InsertTransformParts;

// Check the exact built-in line/point coordinates through INSERT expansion's
// decomposed transform sequence. Other entity types are not yet validated by
// this partial check and retain their existing behavior.
[[nodiscard]] bool lcInsertPrimitiveTransformFinite(const RS_Entity& entity,
    const LC_InsertTransform& transform, const LC_InsertTransformParts& parts);

#endif
