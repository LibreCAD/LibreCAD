/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's import of inserts, tables, text, dimensions, leaders, hatches and images.

#include "lc_filterdxfrwdetail.h"
#include "lc_loopclassifier.h"

using namespace LC_FilterDxfrwDetail;

namespace {

std::int32_t mtextRtlLayout(const DRW_Entity &entity) {
  std::int32_t layout = 0;
  bool inLibreCad = false;
  for (const auto &tag : entity.extData) {
    if (tag && tag->code() == 1001)
      inLibreCad = isLibreCadApp(tag);
    if (inLibreCad && tag && tag->code() == 1071 &&
        tag->type() == DRW_Variant::INTEGER &&
        (tag->content.i == kLegacyRtlLayout || tag->content.i == kLogicalRtlLayout))
      layout = std::max(layout, tag->content.i);
  }
  return layout;
}

// MTEXT group 73, in DWG the BS after the text: 1 = at least, 2 = exact.
// A file may hold another value (0 in the embedded MTEXT of older LibreCAD
// DWG output); it reads as the default and is not written back.
RS_MTextData::MTextLineSpacingStyle mtextLineSpacingStyle(const DRW_MText &mtext) {
  return mtext.linespacingStyle == 2 ? RS_MTextData::Exact : RS_MTextData::AtLeast;
}

constexpr double kTableFallbackDimension = 1.0;

constexpr double kTableFallbackMinTextHeight = 0.1;

enum class TableFallbackCellKind {
  Empty,
  PlainText,
  PlaceholderField,
  PlaceholderBlock,
  PlaceholderAttribute,
  PlaceholderUnknown
};

struct TableFallbackCellDisplay {
  QString text;
  TableFallbackCellKind kind = TableFallbackCellKind::Empty;
};

TableFallbackCellDisplay tableCellDisplay(const DRW_TableCell &cell,
                                          bool tableParseComplete) {
  auto placeholder = [](TableFallbackCellKind kind, const char *text) {
    TableFallbackCellDisplay display;
    display.kind = kind;
    display.text = QString::fromLatin1(text);
    return display;
  };

  if (!tableParseComplete || cell.m_geometryFlags != 0 ||
      cell.m_geometryHandle != 0 || cell.m_overrideFlags != 0 ||
      cell.m_isMerged) {
    return placeholder(TableFallbackCellKind::PlaceholderUnknown, "[TABLE]");
  }

  for (const DRW_TableCellContent &content : cell.m_contents) {
    if (content.m_type == 4)
      return placeholder(TableFallbackCellKind::PlaceholderBlock, "[BLOCK]");
    if (content.m_type == 2 || content.m_handle != 0)
      return placeholder(TableFallbackCellKind::PlaceholderField, "[FIELD]");
    if (!content.m_text.empty()) {
      return {QString::fromUtf8(content.m_text.c_str()),
              TableFallbackCellKind::PlainText};
    }
    if (!content.m_value.m_valueString.empty()) {
      return {QString::fromUtf8(content.m_value.m_valueString.c_str()),
              TableFallbackCellKind::PlainText};
    }
    if (content.m_type != 0 && content.m_type != 1)
      return placeholder(TableFallbackCellKind::PlaceholderUnknown, "[TABLE]");
  }
  if (cell.m_blockHandle != 0)
    return placeholder(TableFallbackCellKind::PlaceholderBlock, "[BLOCK]");
  if (cell.m_valueHandle != 0)
    return placeholder(TableFallbackCellKind::PlaceholderField, "[FIELD]");
  for (const DRW_TableCellAttribute &attribute : cell.m_attributes) {
    if (!attribute.m_text.empty()) {
      return {QString::fromUtf8(attribute.m_text.c_str()),
              TableFallbackCellKind::PlaceholderAttribute};
    }
    if (attribute.m_attdefHandle != 0)
      return placeholder(TableFallbackCellKind::PlaceholderAttribute, "[ATTR]");
  }
  if (!cell.m_attributes.empty())
    return placeholder(TableFallbackCellKind::PlaceholderAttribute, "[ATTR]");
  return {};
}

bool tableFallbackCellIsPlaceholder(TableFallbackCellKind kind) {
  return kind != TableFallbackCellKind::PlainText &&
         kind != TableFallbackCellKind::Empty;
}

double tableColumnWidth(const DRW_TableContent &content, size_t index,
                        RS_FilterDXFRW::TableFallbackRenderSummary *summary) {
  if (index < content.m_columns.size() &&
      std::isfinite(content.m_columns[index].m_width) &&
      content.m_columns[index].m_width > 0.0) {
    return content.m_columns[index].m_width;
  }
  if (summary != nullptr)
    ++summary->clampedDimensionCount;
  return kTableFallbackDimension;
}

double tableRowHeight(const DRW_TableContent &content, size_t index,
                      RS_FilterDXFRW::TableFallbackRenderSummary *summary) {
  if (index < content.m_rows.size() &&
      std::isfinite(content.m_rows[index].m_height) &&
      content.m_rows[index].m_height > 0.0) {
    return content.m_rows[index].m_height;
  }
  if (summary != nullptr)
    ++summary->clampedDimensionCount;
  return kTableFallbackDimension;
}

void appendInsertAttribSidecar(RS_Entity *entity, const DRW_Attrib &attrib,
                               int ordinal) {
  std::vector<std::shared_ptr<DRW_Variant>> payload;
  payload.push_back(std::make_shared<DRW_Variant>(1070, std::int32_t{ordinal}));
  payload.push_back(
      std::make_shared<DRW_Variant>(1070, std::int32_t{attrib.attribFlags}));
  payload.push_back(
      std::make_shared<DRW_Variant>(1070, std::int32_t{attrib.m_fieldLength}));
  payload.push_back(
      std::make_shared<DRW_Variant>(1070, std::int32_t{attrib.attVersion}));
  payload.push_back(std::make_shared<DRW_Variant>(
      1070, std::int32_t{attrib.m_attributeType}));
  payload.push_back(std::make_shared<DRW_Variant>(
      1070, std::int32_t{attrib.lockPosition ? 1 : 0}));
  // The TEXT part of the record that the text entity does not model.
  payload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(attrib.textgen)));
  payload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(attrib.alignH)));
  payload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(attrib.alignV)));
  // The record's own visibility: the text is hidden for the attribute's
  // invisible flag as well, and the two are not one in a file.
  payload.push_back(std::make_shared<DRW_Variant>(
      1070, std::int32_t{attrib.visible ? 1 : 0}));
  payload.push_back(
      std::make_shared<DRW_Variant>(1000, std::string{attrib.tag}));
  payload.push_back(
      std::make_shared<DRW_Variant>(1000, std::string{attrib.text}));
  payload.push_back(std::make_shared<DRW_Variant>(1010, attrib.basePoint));
  payload.push_back(std::make_shared<DRW_Variant>(1011, attrib.secPoint));
  payload.push_back(std::make_shared<DRW_Variant>(1012, attrib.extPoint));
  payload.push_back(std::make_shared<DRW_Variant>(1040, attrib.thickness));
  // A value that is no number would make the reader drop the attribute.
  payload.push_back(std::make_shared<DRW_Variant>(
      1040, std::isfinite(attrib.widthscale) && attrib.widthscale > 0.0
                ? attrib.widthscale
                : 1.0));
  appendTypeSidecar(entity, kInsertAttribMarker, std::move(payload));

  if (!attrib.mtext)
    return;

  const DRW_MText &mtext = *attrib.mtext;
  if (mtext.m_r2018ColumnHeights.size() >
          static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
      mtext.m_r2018AnnotativeData.size() >
          static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
    return;
  }
  std::vector<std::shared_ptr<DRW_Variant>> mtextPayload;
  // The group also retains modeled geometry for detecting edits at export.
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1070, kInsertAttribMTextSchema));
  const std::size_t maxChunkBytes = 240;
  const std::size_t chunkCount =
      mtext.text.empty()
          ? 0
          : (mtext.text.size() + maxChunkBytes - 1) / maxChunkBytes;
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(chunkCount)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.textgen)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.alignH)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.linespacingStyle)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_backgroundFlags)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018IsNotAnnotative ? 1 : 0)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018Version)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018DefaultFlag ? 1 : 0)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018Attachment)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018ColumnType)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018ColumnAutoHeight ? 1 : 0)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070,
      static_cast<std::int32_t>(mtext.m_r2018ColumnFlowReversed ? 1 : 0)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018ColumnHeights.size())));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018AnnotativeData.size())));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018AnnotativeUnknown)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.m_r2018ReallyLocked ? 1 : 0)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1071, static_cast<std::int32_t>(mtext.m_backgroundColor)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1071, static_cast<std::int32_t>(mtext.m_backgroundTransparency)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1071, static_cast<std::int32_t>(mtext.m_r2018ColumnCount)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1071, static_cast<std::int32_t>(mtext.m_r2018AppIdHandle)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1071, static_cast<std::int32_t>(mtext.styleH.ref)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1071, static_cast<std::int32_t>(mtext.m_r2018AnnotativeAppHandle)));
  // The true colour of the background, only where there is one: the reader
  // of this group takes no negative number.
  if (mtext.m_backgroundTrueColor >= 0) {
    mtextPayload.push_back(std::make_shared<DRW_Variant>(
        1071, static_cast<std::int32_t>(mtext.m_backgroundTrueColor)));
  }
  mtextPayload.push_back(std::make_shared<DRW_Variant>(1040, mtext.interlin));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1040, mtext.m_backgroundScale));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1040, mtext.m_r2018RectWidth));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1040, mtext.m_r2018RectHeight));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1040, mtext.m_r2018ExtentsHeight));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1040, mtext.m_r2018ExtentsWidth));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1040, mtext.m_r2018ColumnWidth));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1040, mtext.m_r2018ColumnGutter));
  const auto modeled = static_cast<const RS_MText *>(entity)->getData();
  mtextPayload.push_back(std::make_shared<DRW_Variant>(1040, modeled.height));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(1040, modeled.width));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(1040, modeled.angle));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1040, modeled.lineSpacingFactor));
  for (double height : mtext.m_r2018ColumnHeights)
    mtextPayload.push_back(std::make_shared<DRW_Variant>(1040, height));
  for (std::uint8_t byte : mtext.m_r2018AnnotativeData)
    mtextPayload.push_back(
        std::make_shared<DRW_Variant>(1070, static_cast<std::int32_t>(byte)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(1010, mtext.basePoint));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(1011, mtext.secPoint));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(1012, mtext.extPoint));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1010, mtext.m_r2018XAxisDir));
  mtextPayload.push_back(
      std::make_shared<DRW_Variant>(1011, mtext.m_r2018InsertionPoint));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1010, DRW_Coord(modeled.insertionPoint.x, modeled.insertionPoint.y, 0.0)));
  mtextPayload.push_back(std::make_shared<DRW_Variant>(
      1000, modeled.style.toUtf8().toStdString()));
  for (std::size_t offset = 0; offset < mtext.text.size();) {
    std::size_t length = std::min(maxChunkBytes, mtext.text.size() - offset);
    while (length > 0 && offset + length < mtext.text.size() &&
           (static_cast<unsigned char>(mtext.text[offset + length]) & 0xC0) ==
               0x80) {
      --length;
    }
    if (length == 0)
      length = std::min(maxChunkBytes, mtext.text.size() - offset);
    mtextPayload.push_back(
        std::make_shared<DRW_Variant>(1000, mtext.text.substr(offset, length)));
    offset += length;
  }
  appendTypeSidecar(entity, kInsertAttribMTextMarker, std::move(mtextPayload));

  const bool hasExtendedCommonMetadata =
      mtext.hasDataStorageBinaryData() || !mtext.reactorHandles.empty() ||
      mtext.xDictHandle != 0 || mtext.color != DRW::ColorByLayer ||
      mtext.color24 >= 0 || !mtext.colorName.empty() ||
      mtext.transparency != DRW::Opaque || mtext.hasDwgAcDbColorHandle() ||
      mtext.ltypeScale != 1.0 || mtext.lineType != "BYLAYER" ||
      !mtext.visible || mtext.lWeight != DRW_LW_Conv::widthByLayer ||
      mtext.material != DRW::MaterialByLayer ||
      mtext.shadow != DRW::CastAndReceieveShadows || mtext.shadowHandle != 0 ||
      mtext.plotStyle != DRW::DefaultPlotStyle ||
      mtext.fullVisualStyleHandle != 0 || mtext.faceVisualStyleHandle != 0 ||
      mtext.edgeVisualStyleHandle != 0 || mtext.dwgLayerHandle() != 0 ||
      mtext.dwgLinetypeHandle() != 0;
  if (hasExtendedCommonMetadata) {
    if (mtext.reactorHandles.size() >
        static_cast<std::size_t>(kMaxInsertAttribMTextReactors)) {
      return;
    }
    std::vector<std::shared_ptr<DRW_Variant>> commonPayload;
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1070, kInsertAttribMTextCommonSchema));
    commonPayload.push_back(std::make_shared<DRW_Variant>(
        1070, mtext.hasDataStorageBinaryData() ? 1 : 0));
    commonPayload.push_back(std::make_shared<DRW_Variant>(
        1070, static_cast<std::int32_t>(mtext.reactorHandles.size())));
    const auto appendHandle = [&commonPayload](std::uint32_t handle) {
      commonPayload.push_back(std::make_shared<DRW_Variant>(
          1071, static_cast<std::int32_t>(handle & 0xFFFFFFFFu)));
      commonPayload.push_back(
          std::make_shared<DRW_Variant>(1071, std::int32_t{0}));
    };
    for (const std::uint32_t handle : mtext.reactorHandles)
      appendHandle(handle);
    appendHandle(mtext.xDictHandle);
    commonPayload.push_back(std::make_shared<DRW_Variant>(1070, mtext.color));
    commonPayload.push_back(std::make_shared<DRW_Variant>(1071, mtext.color24));
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1000, mtext.colorName));
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1071, mtext.transparency));
    commonPayload.push_back(std::make_shared<DRW_Variant>(
        1070, mtext.hasDwgAcDbColorHandle() ? 1 : 0));
    appendHandle(mtext.dwgAcDbColorHandle());
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1040, mtext.ltypeScale));
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1000, mtext.lineType));
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1070, mtext.visible ? 1 : 0));
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1070, static_cast<int>(mtext.lWeight)));
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1071, mtext.material));
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1070, static_cast<int>(mtext.shadow)));
    appendHandle(mtext.shadowHandle);
    commonPayload.push_back(
        std::make_shared<DRW_Variant>(1071, mtext.plotStyle));
    appendHandle(mtext.fullVisualStyleHandle);
    appendHandle(mtext.faceVisualStyleHandle);
    appendHandle(mtext.edgeVisualStyleHandle);
    appendHandle(mtext.dwgLayerHandle());
    appendHandle(mtext.dwgLinetypeHandle());
    appendTypeSidecar(entity, kInsertAttribMTextCommonMarker,
                      std::move(commonPayload));
  }

  if (mtext.extData.empty() ||
      mtext.extData.size() > kMaxInsertAttribMTextXDataValues)
    return;

  std::vector<std::shared_ptr<DRW_Variant>> xdataPayload;
  xdataPayload.push_back(
      std::make_shared<DRW_Variant>(1070, kInsertAttribMTextXDataSchema));
  xdataPayload.push_back(std::make_shared<DRW_Variant>(
      1070, static_cast<std::int32_t>(mtext.extData.size())));
  for (const auto &value : mtext.extData) {
    if (!value || value->type() == DRW_Variant::INVALID)
      return;
    const auto type = static_cast<std::int32_t>(value->type());
    xdataPayload.push_back(std::make_shared<DRW_Variant>(1070, type));
    xdataPayload.push_back(std::make_shared<DRW_Variant>(1070, value->code()));
    switch (value->type()) {
    case DRW_Variant::STRING:
      xdataPayload.push_back(
          std::make_shared<DRW_Variant>(1070, value->isLayerRef() ? 1 : 0));
      xdataPayload.push_back(
          std::make_shared<DRW_Variant>(1000, value->c_str()));
      break;
    case DRW_Variant::INTEGER:
      xdataPayload.push_back(
          std::make_shared<DRW_Variant>(1071, value->i_val()));
      break;
    case DRW_Variant::INTEGER64: {
      const std::uint64_t bits = static_cast<std::uint64_t>(value->i64_val());
      xdataPayload.push_back(std::make_shared<DRW_Variant>(
          1071, static_cast<std::int32_t>(static_cast<std::uint32_t>(bits))));
      xdataPayload.push_back(std::make_shared<DRW_Variant>(
          1071,
          static_cast<std::int32_t>(static_cast<std::uint32_t>(bits >> 32u))));
      break;
    }
    case DRW_Variant::DOUBLE:
      xdataPayload.push_back(
          std::make_shared<DRW_Variant>(1040, value->d_val()));
      break;
    case DRW_Variant::COORD:
      if (value->coord() == nullptr)
        return;
      xdataPayload.push_back(
          std::make_shared<DRW_Variant>(1010, *value->coord()));
      break;
    case DRW_Variant::BINARY: {
      const auto *bytes = value->binary();
      if (bytes == nullptr)
        return;
      static constexpr char hex[] = "0123456789ABCDEF";
      std::string encoded;
      encoded.reserve(bytes->size() * 2);
      for (const std::uint8_t byte : *bytes) {
        encoded.push_back(hex[(byte >> 4u) & 0x0Fu]);
        encoded.push_back(hex[byte & 0x0Fu]);
      }
      xdataPayload.push_back(
          std::make_shared<DRW_Variant>(1004, std::move(encoded)));
      break;
    }
    case DRW_Variant::INVALID:
      return;
    }
  }
  appendTypeSidecar(entity, kInsertAttribMTextXDataMarker,
                    std::move(xdataPayload));
}

// Sample count for the cubic-NURBS → quadratic spline-points sampling branch
// in buildHatchSplineEdge. See plan §C.2.
constexpr int kHatchSplineSamples = 64;

} // namespace

/**
 * Implementation of the method which handles inserts.
 */
void RS_FilterDXFRW::addInsert(const DRW_Insert &data) {
  RS_DEBUG->print("RS_FilterDXF::addInsert");

  RS_Vector ip(data.basePoint.x, data.basePoint.y, data.basePoint.z);
  RS_Vector sc(data.xscale, data.yscale, data.zscale);
  RS_Vector sp(data.colspace, data.rowspace);

  // cout << "Insert: " << name << " " << ip << " " << cols << "/" << rows <<
  // endl;

  RS_InsertData d(QString::fromUtf8(data.name.c_str()), ip, sc, data.angle,
                  data.colcount, data.rowcount, sp, nullptr, RS2::NoUpdate);
  d.extrusion = RS_Vector(data.extPoint.x, data.extPoint.y, data.extPoint.z);
  RS_Insert *entity = new RS_Insert(m_currentContainer, d);
  setEntityAttributes(entity, &data);
  RS_DEBUG->Log() << "  id: " << entity->getId();
  //    entity->update();
  m_currentContainer->addEntity(entity);

  // Render block attributes (ATTRIB) attached to this INSERT. Invisible
  // records are retained as hidden text so their tag/owner/order metadata
  // can be reconstructed on the next save.
  // ATTRIB coordinates are in world space (per AutoCAD convention), so
  // each becomes an independent RS_Text in the current container.
  int ordinal = 0;
  for (const auto &att : data.attlist) {
    if (!att)
      continue;
    const bool attributeVisible =
        att->visible && (att->attribFlags & 0x1) == 0;

    // Multi-line ATTRIB (R2018+, ODA spec §20.4.4 Attribute type 2/4):
    // libdxfrw saw the `101 / Embedded Object` DXF marker on the
    // ATTRIB and populated att->mtext from the embedded MTEXT body.
    // Render it as RS_MText so the multi-line content + formatting codes
    // survive; the plain `text` field is the single-line fallback.
    if (att->mtext) {
      DRW_Attrib attribute(*att);
      // Embedded DWG MTEXT has no EED frame; its private RTL marker is on ATTRIB.
      if (!mtextRtlLayout(*attribute.mtext))
        setMTextRtlMarker(*attribute.mtext, mtextRtlLayout(attribute));
      auto *mt = mtextEntityFromDRW(*attribute.mtext);
      mt->setParent(m_currentContainer);
      setEntityAttributes(mt, att.get());
      mt->setVisible(attributeVisible && att->mtext->visible);
      appendInsertAttribSidecar(mt, attribute, ordinal++);
      mt->setOwnerLineage(entity->lineage());
      mt->update();
      m_currentContainer->addEntity(mt);
      continue;
    }

    RS_Vector refPoint(att->basePoint.x, att->basePoint.y);
    RS_Vector secPoint(att->secPoint.x, att->secPoint.y);
    if (att->alignV != 0 || att->alignH != 0 ||
        att->alignH == DRW_Text::HMiddle) {
      if (att->alignH != DRW_Text::HAligned && att->alignH != DRW_Text::HFit) {
        secPoint = RS_Vector(att->basePoint.x, att->basePoint.y);
        refPoint = RS_Vector(att->secPoint.x, att->secPoint.y);
      }
    }

    RS_TextData::VAlign valign = (RS_TextData::VAlign)att->alignV;
    RS_TextData::HAlign halign = (RS_TextData::HAlign)att->alignH;
    RS_TextData::TextGeneration dir;
    if (att->textgen == 2)
      dir = RS_TextData::Backward;
    else if (att->textgen == 4)
      dir = RS_TextData::UpsideDown;
    else
      dir = RS_TextData::None;

    QString sty = QString::fromUtf8(att->style.c_str());
    prepareTextStyleName(sty);
    QString text =
        toNativeSingleLineString(QString::fromUtf8(att->text.c_str()));

    RS_TextData td(refPoint, secPoint, att->height, att->widthscale, valign,
                   halign, dir, text, sty, att->angle * M_PI / 180,
                   RS2::NoUpdate);
    auto textEntity = std::make_unique<RS_Text>(m_currentContainer, td);
    setEntityAttributes(textEntity.get(), att.get());
    textEntity->setVisible(attributeVisible);
    appendInsertAttribSidecar(textEntity.get(), *att, ordinal++);
    textEntity->setOwnerLineage(entity->lineage());
    textEntity->update();
    m_currentContainer->addEntity(textEntity.release());
  }
}

void RS_FilterDXFRW::addTable(const DRW_Table &data) {
  TableFallbackRenderSummary fallbackSummary;
  const bool fallbackRendered = addTableFallback(data, &fallbackSummary);
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addTable(data, fallbackRendered);
    LC_DwgAdvancedMetadata::TableFallbackRenderSummary metadataSummary;
    metadataSummary.tableHandle = data.handle;
    metadataSummary.gridEntityCount = fallbackSummary.gridEntityCount;
    metadataSummary.textEntityCount = fallbackSummary.textEntityCount;
    metadataSummary.placeholderEntityCount =
        fallbackSummary.placeholderEntityCount;
    metadataSummary.unresolvedTextStyleCount =
        fallbackSummary.unresolvedTextStyleCount;
    metadataSummary.clampedDimensionCount =
        fallbackSummary.clampedDimensionCount;
    m_graphic->dwgAdvancedMetadata().updateTableFallbackRenderSummary(
        metadataSummary);
  }
  addInsert(data);
}

bool RS_FilterDXFRW::addTableFallback(const DRW_Table &data,
                                      TableFallbackRenderSummary *summary) {
  if (!data.m_hasSemanticContent || data.m_content.m_rows.empty() ||
      data.m_content.m_columns.empty() || m_currentContainer == nullptr) {
    return false;
  }

  const DRW_TableContent &content = data.m_content;
  const RS_Vector origin(data.basePoint.x, data.basePoint.y, data.basePoint.z);
  RS_Vector xAxis(data.m_horizontalDirection.x, data.m_horizontalDirection.y,
                  data.m_horizontalDirection.z);
  if (!xAxis.valid || xAxis.magnitude() <= RS_TOLERANCE) {
    xAxis = RS_Vector::polar(1.0, data.angle);
  } else {
    xAxis.set(xAxis.x / xAxis.magnitude(), xAxis.y / xAxis.magnitude(),
              xAxis.z / xAxis.magnitude());
  }
  const RS_Vector yAxis = RS_Vector(-xAxis.y, xAxis.x, 0.0);

  std::vector<double> columnOffsets;
  columnOffsets.reserve(content.m_columns.size() + 1);
  columnOffsets.push_back(0.0);
  for (size_t column = 0; column < content.m_columns.size(); ++column) {
    columnOffsets.push_back(columnOffsets.back() +
                            tableColumnWidth(content, column, summary));
  }

  std::vector<double> rowOffsets;
  rowOffsets.reserve(content.m_rows.size() + 1);
  rowOffsets.push_back(0.0);
  for (size_t row = 0; row < content.m_rows.size(); ++row) {
    rowOffsets.push_back(rowOffsets.back() +
                         tableRowHeight(content, row, summary));
  }

  auto tablePoint = [&](double x, double y) {
    return origin + xAxis * x - yAxis * y;
  };
  auto addFallbackRecord = [&](RS_Entity *entity, int row, int column,
                               LC_DwgAdvancedMetadata::TableFallbackRole role) {
    if (m_graphic == nullptr || entity == nullptr)
      return;
    LC_DwgAdvancedMetadata::TableFallbackEntityRecord record;
    record.tableHandle = data.handle;
    record.sourceHandle = data.handle;
    record.row = row;
    record.column = column;
    record.role = role;
    record.entityId = entity->getId();
    m_graphic->dwgAdvancedMetadata().addTableFallbackEntity(record);
  };
  auto addBorder = [&](const RS_Vector &a, const RS_Vector &b, int row,
                       int column) {
    auto *line = new RS_Line{m_currentContainer, {a, b}};
    setEntityAttributes(line, &data);
    line->update();
    addFallbackRecord(line, row, column,
                      LC_DwgAdvancedMetadata::TableFallbackRole::GridLine);
    if (summary != nullptr)
      ++summary->gridEntityCount;
    m_currentContainer->addEntity(line);
  };

  for (size_t column = 0; column < columnOffsets.size(); ++column) {
    const double x = columnOffsets[column];
    addBorder(tablePoint(x, 0.0), tablePoint(x, rowOffsets.back()), -1,
              static_cast<int>(column));
  }
  for (size_t row = 0; row < rowOffsets.size(); ++row) {
    const double y = rowOffsets[row];
    addBorder(tablePoint(0.0, y), tablePoint(columnOffsets.back(), y),
              static_cast<int>(row), -1);
  }

  bool renderedText = false;
  QString style = m_textStyle;
  prepareTextStyleName(style);
  const double angle = std::atan2(xAxis.y, xAxis.x);
  for (size_t row = 0; row < content.m_rows.size(); ++row) {
    const auto &tableRow = content.m_rows[row];
    const size_t cellCount =
        std::min(tableRow.m_cells.size(), content.m_columns.size());
    for (size_t column = 0; column < cellCount; ++column) {
      const DRW_TableCell &tableCell = tableRow.m_cells[column];
      TableFallbackCellDisplay display =
          tableCellDisplay(tableCell, data.m_semanticContentComplete);
      if (display.text.isEmpty())
        continue;
      const bool placeholder = tableFallbackCellIsPlaceholder(display.kind);
      QString text = toNativeString(display.text);
      const double left = columnOffsets[column];
      const double right = columnOffsets[column + 1];
      const double top = rowOffsets[row];
      const double bottom = rowOffsets[row + 1];
      const double cellHeight = std::max(0.1, bottom - top);
      const double cellWidth = std::max(0.1, right - left);
      const RS_Vector insertion =
          tablePoint(left + cellWidth * 0.08, top + cellHeight * 0.25);
      double textHeight = cellHeight * 0.35;
      if (tableCell.m_contentHeight > 0.0 &&
          std::isfinite(tableCell.m_contentHeight)) {
        textHeight = tableCell.m_contentHeight;
      } else if (tableCell.m_height > 0.0 &&
                 std::isfinite(tableCell.m_height)) {
        textHeight = tableCell.m_height * 0.35;
      }
      textHeight = std::max(kTableFallbackMinTextHeight, textHeight);
      if (summary != nullptr && (tableCell.m_textStyleHandle != 0 ||
                                 tableCell.m_textStyleOverrideHandle != 0)) {
        ++summary->unresolvedTextStyleCount;
      }
      RS_MTextData textData(insertion, textHeight, cellWidth * 0.84,
                            RS_MTextData::VATop, RS_MTextData::HALeft,
                            RS_MTextData::LeftToRight, RS_MTextData::AtLeast,
                            1.0, text, style, angle, RS2::NoUpdate);
      auto *mtext = new RS_MText(m_currentContainer, textData);
      setEntityAttributes(mtext, &data);
      mtext->update();
      addFallbackRecord(
          mtext, static_cast<int>(row), static_cast<int>(column),
          placeholder ? LC_DwgAdvancedMetadata::TableFallbackRole::Placeholder
                      : LC_DwgAdvancedMetadata::TableFallbackRole::CellText);
      if (summary != nullptr) {
        ++summary->textEntityCount;
        if (placeholder)
          ++summary->placeholderEntityCount;
      }
      m_currentContainer->addEntity(mtext);
      renderedText = true;
    }
  }

  return renderedText || columnOffsets.size() > 1 || rowOffsets.size() > 1;
}

void RS_FilterDXFRW::prepareTextStyleName(QString &sty) const {
  // use default style for the drawing:
  if (sty.isEmpty()) {
    // japanese, cyrillic:
    if (m_codePage == "ANSI_932" || m_codePage == "ANSI_1251") {
      sty = "Unicode";
    } else {
      sty = m_textStyle;
    }
  } else {
    sty = m_fontList.value(sty, sty);
  }
}

/**
 * Builds an RS_MText entity from a DRW_MText payload, applying the same
 * alignment/drawing-direction/line-spacing/legacy-correction logic that
 * addMText() uses.  Shared between addMText() (standalone MTEXT entities) and
 * addInsert() (block attributes whose `101 / Embedded Object` DXF marker
 * produced an att->mtext payload).  Returns a freshly-constructed entity not
 * yet attached to any container; the caller is responsible for
 * setEntityAttributes() and appending.
 */
RS_MText *RS_FilterDXFRW::mtextEntityFromDRW(const DRW_MText &data) {
  RS_MTextData::VAlign valign;
  RS_MTextData::HAlign halign;
  RS_MTextData::MTextDrawingDirection dir;
  RS_MTextData::MTextLineSpacingStyle lss;

  if (data.textgen <= 3) {
    valign = RS_MTextData::VATop;
  } else if (data.textgen <= 6) {
    valign = RS_MTextData::VAMiddle;
  } else {
    valign = RS_MTextData::VABottom;
  }

  if (data.textgen % 3 == 1) {
    halign = RS_MTextData::HALeft;
  } else if (data.textgen % 3 == 2) {
    halign = RS_MTextData::HACenter;
  } else {
    halign = RS_MTextData::HARight;
  }

  if (data.alignH == 1) {
    dir = RS_MTextData::LeftToRight;
  } else if (data.alignH == 3) {
    dir = RS_MTextData::TopToBottom;
  } else {
    dir = RS_MTextData::ByStyle;
  }

  lss = mtextLineSpacingStyle(data);
  QString mtext = toNativeString(QString::fromUtf8(data.text.c_str()));
  QString sty = QString::fromUtf8(data.style.c_str());
  prepareTextStyleName(sty);

  double interlin = data.interlin;
  double angle = data.angle * M_PI / 180.;
  RS_Vector ip = RS_Vector(data.basePoint.x, data.basePoint.y);

  if (m_oldMText) {
    interlin = data.interlin * 0.96;
    if (valign == RS_MTextData::VABottom) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
      const QStringList tl = mtext.split('\n', Qt::SkipEmptyParts);
#else
      QStringList tl = mtext.split('\n', QString::SkipEmptyParts);
#endif
      if (!tl.isEmpty()) {
        QString txt = tl.at(tl.size() - 1);
        RS_TextData d(RS_Vector(0., 0., 0.), RS_Vector(0., 0., 0.), data.height,
                      1, RS_TextData::VABaseline, RS_TextData::HALeft,
                      RS_TextData::None, txt, sty, 0, RS2::Update);
        auto entity = new RS_Text(nullptr, d);
        double textTail = entity->getMin().y;
        delete entity;
        const auto ot = RS_Vector(0.0, textTail).rotate(angle);
        ip.move(ot);
      }
    }
  }

  // drawingDirection was resolved above (1→LeftToRight, 3→TopToBottom,
  // else→ByStyle), matching the DXF MTEXT group 72 spec. There is no DXF
  // value for RightToLeft; that flag round-trips via XDATA below — when
  // an MTEXT carries a "LibreCad" + 1071 marker, restore the RTL setting.
  const auto rtlLayout = mtextRtlLayout(data);
  if (rtlLayout != 0)
    dir = RS_MTextData::RightToLeft;

  RS_MTextData d(ip, data.height, data.widthscale, valign, halign, dir, lss,
                 interlin, mtext, sty, angle, RS2::NoUpdate);
  d.legacyRtlLayout = rtlLayout == kLegacyRtlLayout;
  return new RS_MText(nullptr, d);
}

/**
 * Implementation of the method which handles
 * multi texts (MTEXT).
 */
void RS_FilterDXFRW::addMText(const DRW_MText &data) {
  RS_DEBUG->print("RS_FilterDXF::addMText: %s", data.text.c_str());
  auto *entity = mtextEntityFromDRW(data);
  entity->setParent(m_currentContainer);
  setEntityAttributes(entity, &data);
  if (data.basePoint.z != 0.0 || data.secPoint.x != 0.0 ||
      data.secPoint.y != 0.0 || data.secPoint.z != 0.0 ||
      data.extPoint.x != 0.0 || data.extPoint.y != 0.0 ||
      data.extPoint.z != 1.0) {
    std::vector<std::shared_ptr<DRW_Variant>> payload;
    payload.push_back(std::make_shared<DRW_Variant>(1010, data.basePoint));
    payload.push_back(std::make_shared<DRW_Variant>(1011, data.secPoint));
    payload.push_back(std::make_shared<DRW_Variant>(1012, data.extPoint));
    appendTypeSidecar(entity, kMTextOcsMarker, std::move(payload));
  }
  entity->update();
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles
 * texts (TEXT).
 */
void RS_FilterDXFRW::addText(const DRW_Text &data) {
  RS_DEBUG->print("RS_FilterDXFRW::addText");
  auto refPoint = RS_Vector(data.basePoint.x, data.basePoint.y);
  auto secPoint = RS_Vector(data.secPoint.x, data.secPoint.y);
  const double angle = data.angle;

  if (data.alignV != 0 || data.alignH != 0 ||
      data.alignH == DRW_Text::HMiddle) {
    // fixme - sand - review this condition
    if (data.alignH != DRW_Text::HAligned && data.alignH != DRW_Text::HFit) {
      secPoint = RS_Vector(data.basePoint.x, data.basePoint.y);
      refPoint = RS_Vector(data.secPoint.x, data.secPoint.y);
    }
  }

  const auto valign = static_cast<RS_TextData::VAlign>(data.alignV);
  const auto halign = static_cast<RS_TextData::HAlign>(data.alignH);
  RS_TextData::TextGeneration dir;
  QString sty = QString::fromUtf8(data.style.c_str());

  if (data.textgen == 2) {
    dir = RS_TextData::Backward;
  } else if (data.textgen == 4) {
    dir = RS_TextData::UpsideDown;
  } else {
    dir = RS_TextData::None;
  }

  const QString text =
      toNativeSingleLineString(QString::fromUtf8(data.text.c_str()));

  prepareTextStyleName(sty);

  RS_DEBUG->print("Text as unicode:");
  RS_DEBUG->printUnicode(text);

  const RS_TextData d(refPoint, secPoint, data.height, data.widthscale, valign,
                      halign, dir, text, sty, angle * M_PI / 180,
                      RS2::NoUpdate);
  auto *entity = new RS_Text(m_currentContainer, d);

  setEntityAttributes(entity, &data);
  if (data.basePoint.z != 0.0 || data.secPoint.z != 0.0 ||
      data.thickness != 0.0 || data.extPoint.x != 0.0 ||
      data.extPoint.y != 0.0 || data.extPoint.z != 1.0) {
    std::vector<std::shared_ptr<DRW_Variant>> payload;
    payload.push_back(std::make_shared<DRW_Variant>(1010, data.basePoint));
    payload.push_back(std::make_shared<DRW_Variant>(1011, data.secPoint));
    payload.push_back(std::make_shared<DRW_Variant>(1012, data.extPoint));
    payload.push_back(std::make_shared<DRW_Variant>(1040, data.thickness));
    appendTypeSidecar(entity, kTextOcsMarker, std::move(payload));
  }
  entity->update();
  m_currentContainer->addEntity(entity);
}

void RS_FilterDXFRW::addAttDef(const DRW_Attdef &data) {
  // LibreCAD has no standalone attribute-definition model. Preserve the
  // visible BLOCK definition as text instead of silently dropping it; the
  // original DXF/DWG attribute fields remain available to libdxfrw callers.
  addText(data);
}

/**
 * Implementation of the method which handles
 * dimensions (DIMENSION).
 */
RS_DimensionData RS_FilterDXFRW::convDimensionData(const DRW_Dimension *data) {
  DRW_Coord crd = data->getDefPoint();
  const RS_Vector defP(crd.x, crd.y);
  crd = data->getTextPoint();
  RS_Vector midP(crd.x, crd.y);
  RS_MTextData::VAlign valign;
  RS_MTextData::HAlign halign;
  RS_MTextData::MTextLineSpacingStyle lss;
  QString sty = QString::fromUtf8(data->getStyle().c_str());

  QString t; //= data.text;

  // middlepoint of text can be 0/0 which is considered to be invalid (!):
  //  0/0 because older QCad versions save the middle of the text as 0/0
  //  although they didn't support saving of the middle of the text.
  if (fabs(crd.x) < 1.0e-6 && fabs(crd.y) < 1.0e-6) {
    midP = RS_Vector(false);
  }

  if (data->getAlign() <= 3) {
    valign = RS_MTextData::VATop;
  } else if (data->getAlign() <= 6) {
    valign = RS_MTextData::VAMiddle;
  } else {
    valign = RS_MTextData::VABottom;
  }

  if (data->getAlign() % 3 == 1) {
    halign = RS_MTextData::HALeft;
  } else if (data->getAlign() % 3 == 2) {
    halign = RS_MTextData::HACenter;
  } else {
    halign = RS_MTextData::HARight;
  }

  if (data->getTextLineStyle() == 1) {
    lss = RS_MTextData::AtLeast;
  } else {
    lss = RS_MTextData::Exact;
  }

  t = toNativeString(QString::fromUtf8(data->getText().c_str()));

  if (sty.isEmpty()) {
    sty = m_dimStyle;
  }

  RS_DEBUG->print("Text as unicode:");
  RS_DEBUG->printUnicode(t);

  const bool customTextLocation = data->type >= 128;

  std::unique_ptr<LC_DimStyle> parsedDimStyleOverride;

  if (!data->extData.empty()) {
    std::unique_ptr<LC_ExtEntityData> extData(
        extractEntityExtData(data->extData));
    parseDimStyleOverride(extData.get(), parsedDimStyleOverride);
  }

  // data needed to add the actual dimension entity
  return RS_DimensionData(defP, midP, valign, halign, lss,
                          data->getTextLineFactor(), t, sty, data->getDir(),
                          data->getHDir(), !customTextLocation,
                          parsedDimStyleOverride.release(),
                          data->getFlipArrow1(), data->getFlipArrow2());
}

/**
 * Implementation of the method which handles
 * aligned dimensions (DIMENSION).
 */
void RS_FilterDXFRW::addDimAlign(const DRW_DimAligned *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addDimAligned");
  if (data == nullptr || m_currentContainer == nullptr) {
    return;
  }

  const RS_DimensionData dimensionData = convDimensionData(data);

  const RS_Vector ext1(data->getDef1Point().x, data->getDef1Point().y);
  const RS_Vector ext2(data->getDef2Point().x, data->getDef2Point().y);

  const RS_DimAlignedData d(ext1, ext2);
  auto *entity = new RS_DimAligned(m_currentContainer, dimensionData, d);
  setEntityAttributes(entity, data);
  entity->updateDimPoint();
  entity->update();
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles
 * linear dimensions (DIMENSION).
 */
void RS_FilterDXFRW::addDimLinear(const DRW_DimLinear *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addDimLinear");
  if (data == nullptr || m_currentContainer == nullptr) {
    return;
  }

  const RS_DimensionData dimensionData = convDimensionData(data);

  const RS_Vector dxt1(data->getDef1Point().x, data->getDef1Point().y);
  const RS_Vector dxt2(data->getDef2Point().x, data->getDef2Point().y);

  const RS_DimLinearData d(dxt1, dxt2, RS_Math::deg2rad(data->getAngle()),
                           RS_Math::deg2rad(data->getOblique()));

  const auto entity = new RS_DimLinear(m_currentContainer, dimensionData, d);
  setEntityAttributes(entity, data);
  entity->update();
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles
 * radial dimensions (DIMENSION).
 */
void RS_FilterDXFRW::addDimRadial(const DRW_DimRadial *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addDimRadial");
  if (data == nullptr || m_currentContainer == nullptr) {
    return;
  }

  const RS_DimensionData dimensionData = convDimensionData(data);
  const RS_Vector dp(data->getDiameterPoint().x, data->getDiameterPoint().y);

  const RS_DimRadialData d(dp, data->getLeaderLength());
  const auto entity = new RS_DimRadial(m_currentContainer, dimensionData, d);

  setEntityAttributes(entity, data);
  entity->update();
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles
 * diametric dimensions (DIMENSION).
 */
void RS_FilterDXFRW::addDimDiametric(const DRW_DimDiametric *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addDimDiametric");
  if (data == nullptr || m_currentContainer == nullptr) {
    return;
  }

  const RS_DimensionData dimensionData = convDimensionData(data);
  const RS_Vector dp(data->getDiameter1Point().x, data->getDiameter1Point().y);

  const RS_DimDiametricData d(dp, data->getLeaderLength());
  const auto entity = new RS_DimDiametric(m_currentContainer, dimensionData, d);

  setEntityAttributes(entity, data);
  entity->update();
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles
 * angular dimensions (DIMENSION).
 */
void RS_FilterDXFRW::addDimAngular(const DRW_DimAngular *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addDimAngular");
  if (data == nullptr || m_currentContainer == nullptr) {
    return;
  }

  const RS_DimensionData dimensionData = convDimensionData(data);
  const RS_Vector dp1(data->getFirstLine1().x, data->getFirstLine1().y);
  const RS_Vector dp2(data->getFirstLine2().x, data->getFirstLine2().y);
  const RS_Vector dp3(data->getSecondLine1().x, data->getSecondLine1().y);
  const RS_Vector dp4(data->getDimPoint().x, data->getDimPoint().y);

  const RS_DimAngularData d(dp1, dp2, dp3, dp4);

  const auto entity = new RS_DimAngular(m_currentContainer, dimensionData, d);

  setEntityAttributes(entity, data);
  entity->update();
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles
 * angular dimensions (DIMENSION).
 */
void RS_FilterDXFRW::addDimAngular3P(const DRW_DimAngular3p *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addDimAngular3P");
  if (data == nullptr || m_currentContainer == nullptr) {
    return;
  }

  const auto &vertexPoint = data->getVertexPoint();

  RS_DimensionData dimensionData = convDimensionData(data);
  const RS_Vector dp1(data->getFirstLine().x, data->getFirstLine().y);
  const RS_Vector dp2(data->getSecondLine().x, data->getSecondLine().y);
  const RS_Vector dp3(vertexPoint.x, vertexPoint.y);
  const RS_Vector dp4 = dimensionData.definitionPoint;
  dimensionData.definitionPoint = RS_Vector(vertexPoint.x, vertexPoint.y);

  const RS_DimAngularData d(dp1, dp2, dp3, dp4);

  const auto entity = new RS_DimAngular(m_currentContainer, dimensionData, d);

  setEntityAttributes(entity, data);
  entity->update();
  m_currentContainer->addEntity(entity);
}

void RS_FilterDXFRW::addDimArc(const DRW_DimArc *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addDimArc");
  if (data == nullptr || m_currentContainer == nullptr) {
    return;
  }
  RS_DimensionData dd = convDimensionData(data);
  RS_Vector centre(data->getArcCenter().x, data->getArcCenter().y);
  double radius = dd.definitionPoint.distanceTo(centre);
  LC_DimArcData arcData(
      radius, radius * std::abs(data->arcEndAngle - data->arcStartAngle),
      centre, RS_Vector::polar(1.0, data->arcEndAngle),
      RS_Vector::polar(1.0, data->arcStartAngle));
  arcData.arcSymbol = data->arcSymbol;
  arcData.isPartial = data->isPartial;
  arcData.hasLeader = data->hasLeader;
  arcData.leaderPt1 = RS_Vector(data->getLeaderPt1().x, data->getLeaderPt1().y);
  arcData.leaderPt2 = RS_Vector(data->leaderPt2.x, data->leaderPt2.y);
  auto dimEntity = new LC_DimArc(m_currentContainer, dd, arcData);
  setEntityAttributes(dimEntity, data);
  dimEntity->update();
  m_currentContainer->addEntity(dimEntity);
}

void RS_FilterDXFRW::addDimOrdinate(const DRW_DimOrdinate *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addDimOrdinate(const DL_DimensionData&, "
                  "const DL_DimOrdinateData&) not yet implemented");
  const RS_DimensionData dimensionData = convDimensionData(data);

  const RS_Vector featurePoint{data->getFirstLine().x, data->getFirstLine().y};
  const RS_Vector leaderEndPoint{data->getSecondLine().x,
                                 data->getSecondLine().y};

  bool ordinateTypeForX = false;
  const int type = data->type;
  if (type & 64) {
    ordinateTypeForX = true;
  }
  const LC_DimOrdinateData d(featurePoint, leaderEndPoint, ordinateTypeForX);
  auto *entity = new LC_DimOrdinate(m_currentContainer, dimensionData, d);
  setEntityAttributes(entity, data);
  entity->update();
  m_currentContainer->addEntity(entity);
}

/**
 * Implementation of the method which handles leader entities.
 */
void RS_FilterDXFRW::addLeader(const DRW_Leader *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addDimLeader");
  const RS_LeaderData d(data->arrow != 0,
                        QString::fromUtf8(data->style.c_str()));
  const auto leader = new RS_Leader(m_currentContainer, d);
  setEntityAttributes(leader, data);

  for (const auto &vert : data->vertexlist) {
    leader->addVertex({vert->x, vert->y});
  }

  leader->update();
  m_currentContainer->addEntity(leader);
}

/**
 * Build an LC_SplinePoints from a DRW_Spline hatch-boundary edge.
 * All degrees converge to a quadratic spline-points representation:
 *   degree==2 fit-points-only          → pass-through as splinePoints
 *   degree==2 control-net              → pass-through as controlPoints
 *   degree==1 or degree==3             → sample 64 points via a throwaway
 *                                        RS_Spline evaluator
 * Returns nullptr on degenerate input. See plan §C.1-§C.3.
 */
LC_SplinePoints *
RS_FilterDXFRW::buildHatchSplineEdge(RS_EntityContainer *hatchLoop,
                                     const DRW_Spline *s) {
  if (s == nullptr)
    return nullptr;
  if (s->degree < 1 || s->degree > 3) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "buildHatchSplineEdge: unsupported degree %d", s->degree);
    return nullptr;
  }
  if (s->controllist.empty() && s->fitlist.empty()) {
    RS_DEBUG->print(
        RS_Debug::D_WARNING,
        "buildHatchSplineEdge: spline edge has neither control nor fit points");
    return nullptr;
  }

  // DXF entity-level splines store "closed" in bit 0; DWG hatch-boundary
  // streams store "periodic" in bit 1 and never set bit 0 (see
  // libraries/libdxfrw/src/drw_entities.cpp parseDwg at lines 2799-2800).
  // Either bit implies a closed curve.
  const bool closed = (s->flags & 0x3) != 0;
  LC_SplinePointsData sd(closed, /*cut*/ false);

  if (s->degree == 2 && s->controllist.empty() && !s->fitlist.empty()) {
    // Branch 1: degree==2 with fit points only — pass through.
    sd.useControlPoints = false;
    for (const auto &fp : s->fitlist) {
      if (fp)
        sd.splinePoints.push_back(RS_Vector{fp->x, fp->y});
    }
  } else if (s->degree == 2 && !s->controllist.empty()) {
    // Branch 2: degree==2 with control net — pass through.
    sd.useControlPoints = true;
    for (const auto &cp : s->controllist) {
      if (cp)
        sd.controlPoints.push_back(RS_Vector{cp->x, cp->y});
    }
    // Only the exact uniform, unweighted wrapped quadratic generated by
    // LibreCAD is known to be equivalent to closed LC_SplinePoints. Remove
    // the two source wrap controls before the latter wraps them again.
    const auto& c = sd.controlPoints;
    const auto& k = s->knotslist;
    bool canonical = s->flags == 2 && s->fitlist.empty() && s->nfit == 0 &&
        s->tgStart.x == 0. && s->tgStart.y == 0. && s->tgStart.z == 0. &&
        s->tgEnd.x == 0. && s->tgEnd.y == 0. && s->tgEnd.z == 0. &&
        s->weightlist.empty() && c.size() == s->controllist.size() &&
        c.size() >= 5 && k.size() == c.size() + 3 &&
        s->ncontrol >= 0 && static_cast<std::size_t>(s->ncontrol) == c.size() &&
        s->nknots >= 0 && static_cast<std::size_t>(s->nknots) == k.size();
    for (std::size_t i=0; canonical && i<k.size(); ++i)
      canonical = std::isfinite(k[i]) && k[i] == static_cast<double>(i);
    for (std::size_t i=0; canonical && i<c.size(); ++i) {
      const auto& point = c[i];
      const auto& original = s->controllist[i];
      canonical = std::isfinite(point.x) && std::isfinite(point.y) &&
                  original && std::isfinite(original->z) && original->z == 0.;
    }
    if (canonical) {
      const auto same = [](const RS_Vector& a,const RS_Vector& b) {
        return a.x==b.x && a.y==b.y;
      };
      canonical = same(c[0],c[c.size()-2]) && same(c[1],c.back());
    }
    if (canonical) {
      sd.controlPoints.resize(c.size()-2);
      // An LC_SplinePoints period begins between its last and first controls;
      // the wrapped B-spline period begins between its first and second.
      std::rotate(sd.controlPoints.begin(),sd.controlPoints.begin()+1,sd.controlPoints.end());
    }
  } else {
    // Branch 3: degree==1 or degree==3. Sample the NURBS at 64 points
    // via a throwaway RS_Spline; the samples become fit points.
    // Fall back to treating control points as a polyline if the knot
    // vector is missing or short.
    const size_t needKnots = s->controllist.size() + size_t(s->degree) + 1;
    if (s->knotslist.size() < needKnots) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
                      "buildHatchSplineEdge: short knot vector (%zu < %zu); "
                      "treating control points as polyline",
                      s->knotslist.size(), needKnots);
      sd.useControlPoints = false;
      for (const auto &cp : s->controllist) {
        if (cp)
          sd.splinePoints.push_back(RS_Vector{cp->x, cp->y});
      }
    } else {
      const bool isRational = (s->flags & 0x4) != 0;
      std::vector<double> weights;
      for (size_t i = 0; i < s->controllist.size(); ++i) {
        const auto &cp = s->controllist[i];
        // DXF stores rational weights in weightlist; DWG hatch-
        // boundary stream stores them on controllist[i]->z. Check
        // both. See plan §C.3.
        double w = 1.0;
        if (isRational && cp) {
          if (i < s->weightlist.size())
            w = s->weightlist[i];
          else
            w = cp->z;
        }
        weights.push_back(w);
      }
      const std::unique_ptr<RS_Spline> tmp =
          makeSplineFromDrw(nullptr, *s, weights);

      sd.useControlPoints = false;
      if (s->controllist.size() >= size_t(s->degree) + 1) {
        // sampled even when no spline type accepts the data, such as a knot
        // vector longer than needed: the evaluation stays within its arrays
        sd.splinePoints.reserve(kHatchSplineSamples);
        tmp->fillStrokePoints(kHatchSplineSamples - 1, sd.splinePoints);
      } else {
        // with fewer than degree + 1 control points the evaluation would read
        // outside its arrays: the edge passes through its control points
        RS_DEBUG->print(RS_Debug::D_WARNING,
                        "buildHatchSplineEdge: too few control points for "
                        "the degree; passing through the control points");
        for (const auto &cp : s->controllist) {
          if (cp)
            sd.splinePoints.push_back(RS_Vector{cp->x, cp->y});
        }
      }
    }
  }

  if (sd.splinePoints.size() < 2 && sd.controlPoints.size() < 2) {
    RS_DEBUG->print(
        RS_Debug::D_WARNING,
        "buildHatchSplineEdge: degenerate spline edge (too few points)");
    return nullptr;
  }

  // Some DWG hatch boundaries encode a geometrically-closed spline with
  // both flag bits unset (and an accompanying 0-length line as a closure
  // marker). Detect endpoint coincidence in the populated point list and
  // flip the closed flag so LoopExtractor treats it as a single closed
  // loop instead of an open edge whose start==end. Closed LC_SplinePoints
  // expects a periodic point list without an explicit closing repeat —
  // drop the duplicate tail when present, also from the points sampled from
  // a flagged closed spline, whose curve AutoCAD ends where it starts.
  if (!sd.splinePoints.empty() &&
      sd.splinePoints.front().distanceTo(sd.splinePoints.back()) <= 1e-8) {
    sd.closed = true;
    if (sd.splinePoints.size() > 2)
      sd.splinePoints.pop_back();
  } else if (!sd.closed && !sd.controlPoints.empty() &&
             sd.controlPoints.front().distanceTo(sd.controlPoints.back()) <=
                 1e-8) {
    sd.closed = true;
    if (sd.controlPoints.size() > 2)
      sd.controlPoints.pop_back();
  }

  return new LC_SplinePoints(hatchLoop, std::move(sd));
}

/**
 * Snap LC_SplinePoints endpoints inside hatchLoop to neighboring line-like
 * edge endpoints when the gap is within 10× ENDPOINT_TOLERANCE (1e-7) but
 * non-zero. Boundary-stream float drift can leave ~1e-9 to ~1e-8 gaps that
 * break LoopExtractor's endpoint-chaining. The 10× window is small enough
 * that geometrically distinct edges never stitch.
 */
void RS_FilterDXFRW::snapSplineEdgeEndpoints(RS_EntityContainer *hatchLoop) {
  if (hatchLoop == nullptr || hatchLoop->count() < 2)
    return;
  constexpr double kSnapWindow = 1e-7; // 10× ENDPOINT_TOLERANCE
  const unsigned int n = hatchLoop->count();

  auto setSplineEnd = [](LC_SplinePoints *sp, bool atFront,
                         const RS_Vector &v) {
    auto &d = sp->getData();
    if (d.useControlPoints && !d.controlPoints.empty()) {
      if (atFront)
        d.controlPoints.front() = v;
      else
        d.controlPoints.back() = v;
    } else if (!d.splinePoints.empty()) {
      if (atFront)
        d.splinePoints.front() = v;
      else
        d.splinePoints.back() = v;
    }
    sp->update();
  };

  for (unsigned int i = 0; i < n; ++i) {
    RS_Entity *cur = hatchLoop->entityAt(i);
    RS_Entity *nxt = hatchLoop->entityAt((i + 1) % n);
    if (cur == nullptr || nxt == nullptr)
      continue;

    const bool curSpline = cur->rtti() == RS2::EntitySplinePoints;
    const bool nxtSpline = nxt->rtti() == RS2::EntitySplinePoints;
    if (curSpline == nxtSpline)
      continue; // line-line or spline-spline

    const RS_Vector curEnd = cur->getEndpoint();
    const RS_Vector nxtBeg = nxt->getStartpoint();
    const double gap = curEnd.distanceTo(nxtBeg);
    if (gap <= 0.0 || gap >= kSnapWindow)
      continue;

    if (curSpline) {
      setSplineEnd(static_cast<LC_SplinePoints *>(cur), /*atFront*/ false,
                   nxtBeg);
    } else {
      setSplineEnd(static_cast<LC_SplinePoints *>(nxt), /*atFront*/ true,
                   curEnd);
    }
  }
}

namespace {
/**
 * Converts the angle of a point on an ellipse, measured from the major axis,
 * to the ellipse parameter of that point.
 */
double ellipseAngleToParameter(double angle, double ratio) {
  return RS_Math::correctAngle(
      std::atan2(std::sin(angle), ratio * std::cos(angle)));
}

// Older LibreCAD writers emitted clockwise angles without negating
// them. Only change interpretation when it restores the directed joins of
// the original path. Unordered endpoint matches can select the wrong half.
void restoreLegacyClockwiseEllipses(RS_EntityContainer &loop) {
  if (loop.count() < 2)
    return;

  const auto clockwiseArc = [](RS_Entity *edge) -> RS_Ellipse * {
    if (edge->rtti() != RS2::EntityEllipse)
      return nullptr;
    auto *ellipse = static_cast<RS_Ellipse *>(edge);
    return ellipse->isEllipticArc() && ellipse->isReversed() ? ellipse : nullptr;
  };
  const RS_Vector min = loop.getMin();
  const RS_Vector max = loop.getMax();
  const double tolerance = LC_LoopUtils::hatchTolerance(
      (max - min).magnitude(), std::max({std::abs(min.x), std::abs(min.y),
                                        std::abs(max.x), std::abs(max.y)}));

  const auto joinsMatch = [&](bool legacy) {
    RS_Entity *previous = loop.last();
    auto *left = clockwiseArc(previous);
    for (RS_Entity *edge : loop) {
      auto *right = clockwiseArc(edge);
      if (left || right) {
        const auto end = legacy && left ? left->getEllipsePoint(-left->getAngle2())
                                        : previous->getEndpoint();
        const auto start = legacy && right ? right->getEllipsePoint(-right->getAngle1())
                                           : edge->getStartpoint();
        if (!end.valid || !start.valid || end.distanceTo(start) > tolerance)
          return false;
      }
      previous = edge;
      left = right;
    }
    return true;
  };
  if (joinsMatch(false) || !joinsMatch(true))
    return;

  for (RS_Entity *edge : loop) {
    if (auto *ellipse = clockwiseArc(edge)) {
      ellipse->setAngle1(RS_Math::correctAngle(-ellipse->getAngle1()));
      ellipse->setAngle2(RS_Math::correctAngle(-ellipse->getAngle2()));
    }
  }
  loop.calculateBorders();
}
} // namespace

/**
 * Implementation of the method which handles hatch entities.
 */
void RS_FilterDXFRW::addHatch(const DRW_Hatch *data) {
  RS_DEBUG->print("RS_FilterDXF::addHatch()");
  double hatchAngle =
      importedHatchAngle(data->angle, m_legacyHatchRadians, data->solid != 0);
  const QString pattern = QString::fromUtf8(data->name.c_str());
  std::optional<double> localAngle;
  if (isMirroredHatch(*data) && !data->solid) {
    if (!m_legacyHatchRadians && !data->patternLines.empty()) {
      localAngle = RS_Math::correctAngle(data->patternLines.front().angle -
                                         hatchAngle);
    } else {
      localAngle = fallbackHatchFamilyAngle(pattern);
    }
    hatchAngle = mirroredHatchAngle(hatchAngle, *localAngle);
  }
  const auto hatch = new RS_Hatch(
      m_currentContainer, RS_HatchData(data->solid, data->scale, hatchAngle, pattern));
  setEntityAttributes(hatch, data);
  // Strip the approximate definition-line tag the writer may have added so
  // a round-trip through LibreCAD never duplicates it: the re-export rebuilds
  // the tag from forExport()'s own approximate flag. The strip is case-
  // insensitive on the 1001 group name. A caller may read whether the import
  // carried the tag through the returned bool (unused today; a future step
  // reads it to tell "this hatch was reconstructed through our placeholder"
  // from "an exact LibreCAD export").
  if (hatch->hasDrwExtData()) {
    auto extData = hatch->getDrwExtData();
    const bool importedApproximate =
        LC_HatchDefinitionLines::stripApproximateTag(extData);
    if (importedApproximate)
      hatch->setDrwExtData(std::move(extData));
  }
  if (data->basePoint.z != 0.0 || data->extPoint.x != 0.0 ||
      data->extPoint.y != 0.0 || data->extPoint.z != 1.0) {
    std::vector<std::shared_ptr<DRW_Variant>> payload;
    payload.push_back(std::make_shared<DRW_Variant>(
        1010, DRW_Coord(0.0, 0.0, data->basePoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1011, DRW_Coord(data->extPoint.x, data->extPoint.y, data->extPoint.z)));
    if (localAngle) {
      // Match the original name on export so changing the pattern does not
      // reuse a definition from a different pattern.
      payload.push_back(std::make_shared<DRW_Variant>(1000, data->name));
      payload.push_back(std::make_shared<DRW_Variant>(1040, *localAngle));
    }
    appendTypeSidecar(hatch, kHatchExtrusionMarker, std::move(payload));
  }
  m_currentContainer->appendEntity(hatch);
  addHatchBoundaryLoops(*hatch, *data);
  RS_DEBUG->print("hatch->update()");
  if (hatch->validate()) {
    hatch->update();
  } else {
    m_graphic->removeEntity(hatch);
    RS_DEBUG->print(RS_Debug::D_ERROR, "RS_FilterDXFRW::endEntity(): updating "
                                       "hatch failed: invalid hatch area");
  }
}

void RS_FilterDXFRW::addHatchBoundaryLoops(RS_Hatch &hatch,
                                            const DRW_Hatch &data) {
  const bool mirrored = isMirroredHatch(data);
  for (const auto &loop : data.looplist) {
    if ((loop->type & 32) == 32) {
      continue;
    }
    const auto hatchLoop = new RS_EntityContainer(&hatch);
    hatchLoop->setLayer(nullptr);
    hatch.addEntity(hatchLoop);

    if ((loop->type & 2) == 2) { // polyline, convert to lines & arcs
      if (loop->objlist.empty())
        continue;
      DRW_LWPolyline *pline =
          static_cast<DRW_LWPolyline *>(loop->objlist.at(0).get());
      RS_Polyline polyline{
          nullptr,
          RS_PolylineData(RS_Vector(false), RS_Vector(false), pline->flags)};
      for (auto const &vert : pline->vertlist) {
        polyline.addVertex(RS_Vector{vert->x, vert->y}, vert->bulge);
      }

      for (const RS_Entity *e :
           lc::LC_ContainerTraverser{polyline, RS2::ResolveNone}.entities()) {
        //   for (RS_Entity* e=polyline.firstEntity(); e;
        //   e=polyline.nextEntity()) {
        RS_Entity *tmp = e->clone();
        tmp->reparent(hatchLoop);
        tmp->setLayer(nullptr);
        hatchLoop->addEntity(tmp);
      }
    } else {
      RS_Entity *e = nullptr;
      for (unsigned int j = 0; j < loop->objlist.size(); j++) {
        e = nullptr;
        auto &ent = loop->objlist.at(j);
        switch (ent->eType) {
        case DRW::LINE: {
          const auto e2 = static_cast<DRW_Line *>(ent.get());
          e = new RS_Line{hatchLoop,
                          {{e2->basePoint.x, e2->basePoint.y},
                           {e2->secPoint.x, e2->secPoint.y}}};
          break;
        }
        case DRW::ARC: {
          const auto e2 = static_cast<DRW_Arc *>(ent.get());
          if (e2->isccw && e2->staangle < 1.0e-6 &&
              e2->endangle > RS_Math::deg2rad(360) - 1.0e-6) {
            e = new RS_Circle(
                hatchLoop, {{e2->basePoint.x, e2->basePoint.y}, e2->radious});
          } else {
            if (e2->isccw) {
              e = new RS_Arc(
                  hatchLoop,
                  RS_ArcData(RS_Vector(e2->basePoint.x, e2->basePoint.y),
                             e2->radious, RS_Math::correctAngle(e2->staangle),
                             RS_Math::correctAngle(e2->endangle), false));
            } else {
              e = new RS_Arc(
                  hatchLoop,
                  RS_ArcData(
                      RS_Vector(e2->basePoint.x, e2->basePoint.y), e2->radious,
                      RS_Math::correctAngle(2 * M_PI - e2->staangle),
                      RS_Math::correctAngle(2 * M_PI - e2->endangle), true));
            }
          }
          break;
        }
        case DRW::ELLIPSE: {
          const auto e2 = static_cast<DRW_Ellipse *>(ent.get());
          double ang1 = 0.0;
          double ang2 = 0.0;
          // Only coincident directions make a full ellipse. A wrapped
          // interval can exceed one turn and still describe a partial arc.
          const double sweep =
              std::remainder(e2->endparam - e2->staparam, 2. * M_PI);
          if (std::abs(sweep) > 1.0e-10) {
            // The angles of a clockwise edge are stored negated, as for arcs.
            const double sign = e2->isccw ? 1.0 : -1.0;
            ang1 = ellipseAngleToParameter(sign * e2->staparam, e2->ratio);
            ang2 = ellipseAngleToParameter(sign * e2->endparam, e2->ratio);
          }
          e = new RS_Ellipse{hatchLoop,
                             {{e2->basePoint.x, e2->basePoint.y},
                              {e2->secPoint.x, e2->secPoint.y},
                              e2->ratio,
                              ang1,
                              ang2,
                              !e2->isccw}};
          break;
        }
        case DRW::SPLINE: {
          e = buildHatchSplineEdge(hatchLoop,
                                   static_cast<DRW_Spline *>(ent.get()));
          break;
        }
        default:
          break;
        }
        if (e != nullptr) {
          e->setLayer(nullptr);
          hatchLoop->addEntity(e);
        }
      }
      restoreLegacyClockwiseEllipses(*hatchLoop);
      // After all explicit-segment edges are attached, snap spline
      // endpoints to neighboring line endpoints if a tiny float gap
      // is the only thing standing between LoopExtractor and a closed
      // chain. See plan §C.1.
      snapSplineEdgeEndpoints(hatchLoop);
    }
    // All edges were read in OCS. Reflect the completed loop only once.
    if (mirrored)
      hatchLoop->mirror(RS_Vector(0.0, 0.0), RS_Vector(0.0, 1.0));
  }
}

/**
 * Implementation of the method which handles image entities.
 */
void RS_FilterDXFRW::addImage(const DRW_Image *data) {
  RS_DEBUG->print("RS_FilterDXF::addImage");
  if (m_graphic != nullptr && data != nullptr)
    m_graphic->dwgAdvancedMetadata().addRasterImage(*data, false);

  if (data == nullptr)
    return;

  const RS_Vector ip(data->basePoint.x, data->basePoint.y);
  const RS_Vector uv(data->secPoint.x, data->secPoint.y);
  const RS_Vector vv(data->vVector.x, data->vVector.y);
  const RS_Vector size(data->sizeu, data->sizev);

  const auto image =
      new RS_Image(m_currentContainer,
                   RS_ImageData(data->ref, ip, uv, vv, size, QString(),
                                data->brightness, data->contrast, data->fade));

  setEntityAttributes(image, data);
  if (data->basePoint.z != 0.0 || data->secPoint.z != 0.0 ||
      data->vVector.z != 0.0) {
    std::vector<std::shared_ptr<DRW_Variant>> payload;
    payload.push_back(std::make_shared<DRW_Variant>(
        1010,
        DRW_Coord(data->basePoint.x, data->basePoint.y, data->basePoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1011, DRW_Coord(data->secPoint.x, data->secPoint.y, data->secPoint.z)));
    payload.push_back(std::make_shared<DRW_Variant>(
        1012, DRW_Coord(data->vVector.x, data->vVector.y, data->vVector.z)));
    appendTypeSidecar(image, kImageFrameMarker, std::move(payload));
  }
  m_currentContainer->appendEntity(image);
}

/**
 * Implementation of the method which handles WIPEOUT entities.
 *
 * WIPEOUT shares the IMAGE binary layout but only the polygon (clipPath) and
 * the IMAGE's frame parameters (basePoint, secPoint=uVector, vVector,
 * sizeu/sizev) are meaningful — there's no raster file behind it.
 *
 * Group 11/12 are single-pixel U/V vectors.  With the half-pixel origin
 * offset, the WCS transform is:
 *     P_wcs = basePoint + (px + 0.5) * uVector + (py + 0.5) * vVector.
 * The clip coordinates already express the image size; sizeu/sizev must not
 * multiply the vectors again.
 */
void RS_FilterDXFRW::addWipeout(const DRW_Wipeout *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addWipeout");
  if (m_graphic != nullptr && data != nullptr)
    m_graphic->dwgAdvancedMetadata().addRasterImage(*data, true);
  if (data == nullptr || data->clipPath.empty()) {
    return;
  }

  LC_WipeoutData wipeoutData;
  wipeoutData.hasNativeFrame = true;
  wipeoutData.insertionPoint =
      RS_Vector(data->basePoint.x, data->basePoint.y, data->basePoint.z);
  wipeoutData.uPixel =
      RS_Vector(data->secPoint.x, data->secPoint.y, data->secPoint.z);
  wipeoutData.vPixel =
      RS_Vector(data->vVector.x, data->vVector.y, data->vVector.z);
  wipeoutData.sizeU = data->sizeu;
  wipeoutData.sizeV = data->sizev;
  wipeoutData.displayProps = data->m_displayProps;
  wipeoutData.imageDefHandle = data->ref;
  wipeoutData.imageDefReactorHandle = data->m_imageDefReactorHandle;
  wipeoutData.clip = data->clip;
  wipeoutData.brightness = data->brightness;
  wipeoutData.contrast = data->contrast;
  wipeoutData.fade = data->fade;
  wipeoutData.clipBoundaryType = data->m_clipBoundaryType;
  wipeoutData.clipMode = data->clipMode;
  wipeoutData.clipPath.reserve(data->clipPath.size());
  for (const DRW_Coord &clipPoint : data->clipPath)
    wipeoutData.clipPath.emplace_back(clipPoint.x, clipPoint.y, clipPoint.z);

  auto w =
      std::make_unique<LC_Wipeout>(m_currentContainer, std::move(wipeoutData));
  setEntityAttributes(w.get(), data);
  m_currentContainer->appendEntity(w.release());
}

/**
 * Build an LC_MLeader from a parsed DRW_MLeader (ODA spec §20.4.48).
 *
 * MLEADER carries a multi-root callout structure plus either text or block
 * content.  This conversion captures the geometric structure (roots →
 * leader lines → points) and content reference.  Style-handle resolution
 * (against LC_MLeaderStyleList) is still metadata-only, but we preserve the
 * DWG handle references needed for native re-export.
 */
void RS_FilterDXFRW::addMLeader(const DRW_MLeader *data) {
  RS_DEBUG->print("RS_FilterDXFRW::addMLeader");
  if (data == nullptr)
    return;
  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addMLeader(*data);
  }

  LC_MLeaderData md;
  md.roots.reserve(data->context.roots.size());
  for (const auto &r : data->context.roots) {
    LC_MLeaderRoot root;
    root.connectionPoint = RS_Vector(r.connectionPoint.x, r.connectionPoint.y);
    root.direction = RS_Vector(r.direction.x, r.direction.y);
    root.landingDistance = r.landingDistance;
    root.attachmentDirection = r.attachmentDirection;
    root.leaderLines.reserve(r.leaderLines.size());
    for (const auto &ll : r.leaderLines) {
      LC_MLeaderLine line;
      line.leaderLineIndex = ll.leaderLineIndex;
      line.points.reserve(ll.points.size());
      for (const auto &p : ll.points) {
        line.points.emplace_back(p.x, p.y);
      }
      root.leaderLines.push_back(std::move(line));
    }
    md.roots.push_back(std::move(root));
  }

  md.contentBasePoint = RS_Vector(data->context.contentBasePoint.x,
                                  data->context.contentBasePoint.y);
  md.basePoint =
      RS_Vector(data->context.basePoint.x, data->context.basePoint.y);

  md.hasTextContents = data->context.hasTextContents;
  md.hasBlockContents =
      !data->context.hasTextContents && data->context.hasContentsBlock;
  if (md.hasTextContents) {
    md.textLabel =
        toNativeString(QString::fromUtf8(data->context.textLabel.c_str()));
    md.textLocation =
        RS_Vector(data->context.textLocation.x, data->context.textLocation.y);
    md.textHeight = data->context.textHeight;
    md.textRotation = data->context.textRotation;
    md.boundaryWidth = data->context.boundaryWidth;
    md.boundaryHeight = data->context.boundaryHeight;
    md.textColor = data->context.textColor;
  }
  if (md.hasBlockContents) {
    md.blockLocation =
        RS_Vector(data->context.blockLocation.x, data->context.blockLocation.y);
    md.blockScale =
        RS_Vector(data->context.blockScale.x, data->context.blockScale.y,
                  data->context.blockScale.z);
    md.blockRotation = data->context.blockRotation;
    // Resolve the content block handle -> block name so LC_MLeader can render
    // the block symbol the leader points at.  The context's
    // blockTableRecordHandle is authoritative; fall back to the entity-level
    // style block handle.
    std::uint32_t blockHandle = data->context.blockTableRecordHandle.ref != 0
                                    ? data->context.blockTableRecordHandle.ref
                                    : data->styleBlockHandle.ref;
    if (blockHandle != 0)
      resolveBlockNameByHandle(blockHandle, md.blockName);
  }

  md.leaderType = data->leaderType;
  md.leaderColor = data->leaderColor;
  md.landingDistance = data->landingDistance;
  md.arrowSize = data->defaultArrowHeadSize;
  md.landingEnabled = data->landingEnabled;
  md.doglegEnabled = data->doglegEnabled;
  md.contentType = data->styleContentType;
  md.scaleFactor = data->scaleFactor;
  md.dwgStyleHandle = data->styleHandle.ref;
  md.dwgLeaderLineTypeHandle = data->leaderLineTypeHandle.ref;
  md.dwgArrowHeadHandle = data->arrowHeadHandle.ref;
  md.dwgTextStyleHandle = data->styleTextStyleHandle.ref != 0
                              ? data->styleTextStyleHandle.ref
                              : data->context.textStyleHandle.ref;
  md.dwgBlockHandle = data->styleBlockHandle.ref != 0
                          ? data->styleBlockHandle.ref
                          : data->context.blockTableRecordHandle.ref;

  auto m = std::make_unique<LC_MLeader>(m_currentContainer, std::move(md));
  setEntityAttributes(m.get(), data);
  m_currentContainer->appendEntity(m.release());
}
