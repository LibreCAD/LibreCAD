/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_FILTERDXFRWINSERTATTRIBSIDECAR_H
#define LC_FILTERDXFRWINSERTATTRIBSIDECAR_H

// The XDATA sidecar that carries an insert's attributes through DXF and DWG export.
// Shared by RS_FilterDXFRW's translation units only; not an interface for other code.

#include "lc_filterdxfrwdetail.h"

namespace LC_FilterDxfrwDetail {

struct InsertAttribSidecar {
  int ordinal = -1;
  int flags = 0;
  int fieldLength = 0;
  int attVersion = 0;
  int attributeType = 1;
  bool lockPosition = false;
  int textgen = 0; // ATTRIB group 71, generation flags
  int alignH = 0;  // ATTRIB group 72 as read
  int alignV = 0;  // ATTRIB group 74 as read
  bool recordVisible = true; // common group 60 of the ATTRIB as read
  std::string tag;
  std::string value; // ATTRIB group 1 as read, in the file's own spelling
  struct MText {
    std::string text;
    int textgen = 1;
    int alignH = 1;
    int linespacingStyle = 1;
    double interlin = 1.0;
    double originalHeight = 0.0;
    double originalWidth = 0.0;
    double originalAngle = 0.0;
    double originalSpacing = 1.0;
    DRW_Coord originalPosition;
    std::string originalStyle;
    int backgroundFlags = 0;
    double backgroundScale = 0.0;
    int backgroundColor = 0;
    int backgroundTrueColor = -1; // group 421; -1: none
    int backgroundTransparency = 0;
    bool r2018IsNotAnnotative = false;
    int r2018Version = 0;
    bool r2018DefaultFlag = false;
    std::uint32_t r2018AppIdHandle = 0;
    int r2018Attachment = 0;
    DRW_Coord r2018XAxisDir;
    DRW_Coord r2018InsertionPoint;
    double r2018RectWidth = 0.0;
    double r2018RectHeight = 0.0;
    double r2018ExtentsHeight = 0.0;
    double r2018ExtentsWidth = 0.0;
    int r2018ColumnType = 0;
    int r2018ColumnCount = 0;
    double r2018ColumnWidth = 0.0;
    double r2018ColumnGutter = 0.0;
    bool r2018ColumnAutoHeight = false;
    bool r2018ColumnFlowReversed = false;
    std::vector<double> r2018ColumnHeights;
    std::vector<std::uint8_t> annotativeData;
    int annotativeUnknown = 0;
    std::uint32_t annotativeAppHandle = 0;
    bool reallyLocked = false;
    std::uint32_t styleHandle = 0;
    bool hasDataStorageBinaryData = false;
    std::vector<std::uint32_t> reactorHandles;
    std::uint32_t xDictHandle = 0;
    int color = DRW::ColorByLayer;
    int color24 = -1;
    std::string colorName;
    int transparency = DRW::Opaque;
    bool hasAcDbColorHandle = false;
    std::uint32_t acDbColorHandle = 0;
    double ltypeScale = 1.0;
    std::string lineType = "BYLAYER";
    bool visible = true;
    int lineWeight = static_cast<int>(DRW_LW_Conv::widthByLayer);
    std::uint32_t material = DRW::MaterialByLayer;
    int shadow = static_cast<int>(DRW::CastAndReceieveShadows);
    std::uint32_t shadowHandle = 0;
    std::uint32_t plotStyle = DRW::DefaultPlotStyle;
    std::uint32_t fullVisualStyleHandle = 0;
    std::uint32_t faceVisualStyleHandle = 0;
    std::uint32_t edgeVisualStyleHandle = 0;
    std::uint32_t layerHandle = 0;
    std::uint32_t linetypeHandle = 0;
    std::vector<std::shared_ptr<DRW_Variant>> xdata;
    DRW_Coord basePoint;
    DRW_Coord secPoint;
    DRW_Coord extPoint{0.0, 0.0, 1.0};
  } mtext;
  bool hasMText = false;
  DRW_Coord basePoint; // ATTRIB group 10, OCS
  DRW_Coord secPoint;  // ATTRIB group 11, OCS
  DRW_Coord extPoint{0.0, 0.0, 1.0};
  double thickness = 0.0;
  double widthFactor = 1.0; // ATTRIB group 41
};

bool decodeInsertAttribMTextXData(
    const std::vector<std::shared_ptr<DRW_Variant>> &encoded,
    std::vector<std::shared_ptr<DRW_Variant>> &decoded);
bool decodeInsertAttribMTextCommon(
    const std::vector<std::shared_ptr<DRW_Variant>> &encoded,
    InsertAttribSidecar::MText &decoded);
std::optional<InsertAttribSidecar>
extractInsertAttribSidecar(const RS_Entity *entity);

} // namespace LC_FilterDxfrwDetail

#endif
