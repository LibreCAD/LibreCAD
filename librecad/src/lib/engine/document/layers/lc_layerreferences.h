// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <utility>
#include <vector>
#include "rs_block.h"
#include "rs_graphic.h"

namespace LC_LayerReferences {
// DXF can supply 1003 as a plain string variant. Unresolved DWG handles
// have a placeholder spelling which must never be matched as a layer name.
inline bool isName(const DRW_Variant* value) {
    return value && value->code() == 1003 && value->type() == DRW_Variant::STRING &&
           value->content.s && !value->activeDwgLayerReference();
}

// Visit stored children only. Do not expand INSERTs or follow block references.
// Renames include undo history, whereas warnings concern only live entities.
template<class Visitor>
void visit(RS_Graphic& graphic, bool includeDeleted, Visitor visitor) {
    std::vector<RS_EntityContainer*> pending{&graphic};
    for (unsigned i = 0; i < graphic.countBlocks(); ++i) {
        pending.push_back(graphic.blockAt(i));
    }
    while (!pending.empty()) {
        auto* container = pending.back();
        pending.pop_back();
        if (!container || (!includeDeleted && container->isDeleted())) {
            continue;
        }
        for (auto* entity : std::as_const(*container)) {
            if (!entity || (!includeDeleted && entity->isDeleted())) {
                continue;
            }
            if (entity->isContainer()) {
                if (auto* child = dynamic_cast<RS_EntityContainer*>(entity)) {
                    pending.push_back(child);
                }
            }
            if (entity->hasDrwExtData()) {
                visitor(*entity);
            }
        }
    }
}
} // namespace LC_LayerReferences
