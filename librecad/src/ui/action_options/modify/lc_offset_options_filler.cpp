/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
 * Copyright (C) 2026 sand1024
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

#include "lc_offset_options_filler.h"

#include "rs_modification.h"

#include "lc_action_modify_offset.h"
#include "lc_enum_descriptor.h"

void LC_OffsetOptionsFiller::fillToolOptionsContainer(LC_PropertyContainer* container) {
    auto action = static_cast<LC_ActionModifyOffset*>(m_action);

    addBoolean({
                   "a_fixed",
                   tr("Fixed Distance"),
                   tr("If checked, fixed distance of offset will be used, otherwise it will be defined by mouse.")
               }, [action]()-> bool {
                   return action->isFixedDistance();
               }, [action](bool val)-> void {
                   action->setDistanceFixed(val);
               }, container);

    addLinearDistance({"a_distance", tr("Distance"), tr("Distance for offset from original entity")}, [action]() {
                          return action->getDistance();
                      }, [action](double val) {
                          action->setDistance(val);
                      }, container, [action](LC_PropertyViewDescriptor&) {
                          return !action->isFixedDistance();
                      });

    addBoolean({"a_keepOriginals", tr("Keep originals"), tr("If checked, original entities will survive, otherwise they will be removed")},
               [action]()-> bool {
                   return action->isKeepOriginals();
               }, [action](bool val)-> void {
                   action->setKeepOriginals(val);
               }, container);

    static const LC_EnumDescriptor modes{"offsetMode", {{0, tr("Curve")}, {1, tr("Area")}}};
    addEnum({"a_offsetMode", tr("Offset mode"),
             tr("Area offsets closed line/arc polylines, circles, full ellipses and closed splines. Pick inside to shrink or outside to grow. The result is one or more ordinary contours.")},
            &modes, [action] { return action->offsetMode() == LC_OffsetMode::Area ? 1 : 0; },
            [action](int value) { action->setOffsetMode(value == 1 ? LC_OffsetMode::Area : LC_OffsetMode::Curve); },
            container);
    if (action->offsetMode() == LC_OffsetMode::Area) {
        static const LC_EnumDescriptor rules{"offsetFillRule", {{0, tr("Nonzero")}, {1, tr("Even-odd")}}};
        addEnum({"a_fillRule", tr("Fill rule"),
                 tr("Nonzero counts winding direction. Even-odd toggles inside and outside at each crossing.")},
                &rules, [action] { return action->fillRule() == LC_CurveFillRule::EvenOdd ? 1 : 0; },
                [action](int value) { action->setFillRule(value == 1 ? LC_CurveFillRule::EvenOdd : LC_CurveFillRule::NonZero); },
                container);
    }
    static const LC_EnumDescriptor joins{"offsetJoin", {{0, tr("Miter")}, {1, tr("Round")}}};
    addEnum({"a_offsetJoin", tr("Polyline corners"),
             tr("Choose Miter or Round for outer polyline corners. Unsafe miters and tips farther than four times the offset distance stay round.")},
            &joins, [action] { return action->offsetJoin() == LC_OffsetJoin::Round ? 1 : 0; },
            [action](int value) { action->setOffsetJoin(value == 1 ? LC_OffsetJoin::Round : LC_OffsetJoin::Miter); },
            container, [action](LC_PropertyViewDescriptor&) { return action->offsetMode() == LC_OffsetMode::Area; });

    addBoolean({"a_editableOffsetCurve", tr("Editable Offset Curve"),
                tr("Keep eligible offsets of ellipses, splines, parabolas and bounded hyperbolas editable.")},
               [action] { return action->isEditableOffsetCurve(); },
               [action](bool enabled) { action->setEditableOffsetCurve(enabled); }, container,
               [action](LC_PropertyViewDescriptor&) { return action->offsetMode() == LC_OffsetMode::Area; });

    addBoolean({"a_multiCopy", tr("Multiple"), tr("If checked, multiple copies will be created")}, [action]()-> bool {
                   return action->isUseMultipleCopies();
               }, [action](bool val)-> void {
                   action->setUseMultipleCopies(val);
               }, container);

    addIntSpinbox({"a_number", tr("Copies"), tr("Number of copies to create")}, [action]()-> int {
                      return action->getCopiesNumber();
                  }, [action](int val)-> void {
                      action->setCopiesNumber(val);
                  }, container, 1, RS_OffsetData::kMaximumOffsetCopies, [action](LC_PropertyViewDescriptor&) {
                      return !action->isUseMultipleCopies();
                  });

    addBoolean({
                   "a_currentAttrs",
                   tr("Current attributes"),
                   tr("If checked, current attributes will be applied to created entities, otherwise original ones will be used")
               }, [action]()-> bool {
                   return action->isUseCurrentAttributes();
               }, [action](bool val)-> void {
                   action->setUseCurrentAttributes(val);
               }, container);

    addBoolean({
                   "a_currentLayer",
                   tr("Current layer"),
                   tr("If checked, created entities will be placed into current layer, otherwise they will be in original layers")
               }, [action]()-> bool {
                   return action->isUseCurrentLayer();
               }, [action](bool val)-> void {
                   action->setUseCurrentLayer(val);
               }, container);
}
