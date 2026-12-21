/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// The XDATA sidecar that carries an insert's attributes through DXF and DWG export.

#include "lc_filterdxfrwinsertattribsidecar.h"

namespace LC_FilterDxfrwDetail {

bool decodeInsertAttribMTextXData(
    const std::vector<std::shared_ptr<DRW_Variant>> &encoded,
    std::vector<std::shared_ptr<DRW_Variant>> &decoded) {
  auto nextInteger = [&encoded](std::size_t &index, int &value) {
    if (index >= encoded.size() || !encoded[index] ||
        encoded[index]->type() != DRW_Variant::INTEGER)
      return false;
    value = encoded[index++]->i_val();
    return true;
  };
  auto nextValue = [&encoded](std::size_t &index, int code,
                              DRW_Variant::TYPE type,
                              std::shared_ptr<DRW_Variant> &value) {
    if (index >= encoded.size() || !encoded[index] ||
        encoded[index]->type() != type)
      return false;
    const auto &source = encoded[index++];
    switch (type) {
    case DRW_Variant::STRING:
      if (source->content.s == nullptr)
        return false;
      value = std::make_shared<DRW_Variant>(code, *source->content.s);
      break;
    case DRW_Variant::INTEGER:
      value = std::make_shared<DRW_Variant>(code, source->i_val());
      break;
    case DRW_Variant::DOUBLE:
      if (!std::isfinite(source->d_val()))
        return false;
      value = std::make_shared<DRW_Variant>(code, source->d_val());
      break;
    case DRW_Variant::COORD:
      if (source->coord() == nullptr || !std::isfinite(source->coord()->x) ||
          !std::isfinite(source->coord()->y) ||
          !std::isfinite(source->coord()->z))
        return false;
      value = std::make_shared<DRW_Variant>(code, *source->coord());
      break;
    case DRW_Variant::INTEGER64:
    case DRW_Variant::BINARY:
    case DRW_Variant::INVALID:
      return false;
    }
    return true;
  };

  std::size_t index = 0;
  int schema = 0;
  int count = 0;
  if (!nextInteger(index, schema) || schema != kInsertAttribMTextXDataSchema ||
      !nextInteger(index, count) || count < 0 ||
      count > kMaxInsertAttribMTextXDataValues)
    return false;
  decoded.clear();
  decoded.reserve(static_cast<std::size_t>(count));
  for (int item = 0; item < count; ++item) {
    int typeValue = 0;
    int code = 0;
    if (!nextInteger(index, typeValue) || !nextInteger(index, code) ||
        typeValue < DRW_Variant::STRING || typeValue > DRW_Variant::BINARY ||
        code < 1000 || code > 1071)
      return false;
    const auto type = static_cast<DRW_Variant::TYPE>(typeValue);
    std::shared_ptr<DRW_Variant> value;
    if (type == DRW_Variant::STRING) {
      int layerRef = 0;
      if (!nextInteger(index, layerRef) || (layerRef != 0 && layerRef != 1) ||
          index >= encoded.size() || !encoded[index] ||
          encoded[index]->type() != DRW_Variant::STRING ||
          encoded[index]->content.s == nullptr)
        return false;
      value = std::make_shared<DRW_Variant>(code, *encoded[index]->content.s,
                                            layerRef != 0);
      ++index;
    } else if (type == DRW_Variant::INTEGER64) {
      if (index + 1 >= encoded.size() || !encoded[index] ||
          !encoded[index + 1] ||
          encoded[index]->type() != DRW_Variant::INTEGER ||
          encoded[index + 1]->type() != DRW_Variant::INTEGER)
        return false;
      const std::uint64_t low =
          static_cast<std::uint32_t>(encoded[index++]->i_val());
      const std::uint64_t high =
          static_cast<std::uint32_t>(encoded[index++]->i_val());
      const std::uint64_t bits = low | (high << 32u);
      std::int64_t restored = 0;
      std::memcpy(&restored, &bits, sizeof(restored));
      value = std::make_shared<DRW_Variant>(code, restored);
    } else if (type == DRW_Variant::BINARY) {
      if (index >= encoded.size() || !encoded[index] ||
          encoded[index]->type() != DRW_Variant::STRING ||
          encoded[index]->content.s == nullptr)
        return false;
      const std::string hex = *encoded[index++]->content.s;
      if ((hex.size() & 1u) != 0)
        return false;
      std::vector<std::uint8_t> bytes;
      bytes.reserve(hex.size() / 2);
      auto hexValue = [](char c) -> int {
        if (c >= '0' && c <= '9')
          return c - '0';
        if (c >= 'A' && c <= 'F')
          return c - 'A' + 10;
        if (c >= 'a' && c <= 'f')
          return c - 'a' + 10;
        return -1;
      };
      for (std::size_t offset = 0; offset < hex.size(); offset += 2) {
        const int high = hexValue(hex[offset]);
        const int low = hexValue(hex[offset + 1]);
        if (high < 0 || low < 0)
          return false;
        bytes.push_back(static_cast<std::uint8_t>((high << 4) | low));
      }
      value = std::make_shared<DRW_Variant>(code, std::move(bytes));
    } else {
      const DRW_Variant::TYPE storageType = type;
      if (!nextValue(index, code, storageType, value))
        return false;
    }
    decoded.push_back(std::move(value));
  }
  return index == encoded.size();
}

bool decodeInsertAttribMTextCommon(
    const std::vector<std::shared_ptr<DRW_Variant>> &encoded,
    InsertAttribSidecar::MText &decoded) {
  std::size_t index = 0;
  const auto nextInteger = [&encoded](std::size_t &position, int code,
                                      int &value) {
    if (position >= encoded.size() || !encoded[position] ||
        encoded[position]->code() != code ||
        encoded[position]->type() != DRW_Variant::INTEGER)
      return false;
    value = encoded[position++]->i_val();
    return true;
  };
  const auto nextHandle = [&encoded](std::size_t &position,
                                     std::uint32_t &handle) {
    if (position + 1 >= encoded.size() || !encoded[position] ||
        !encoded[position + 1] || encoded[position]->code() != 1071 ||
        encoded[position + 1]->code() != 1071 ||
        encoded[position]->type() != DRW_Variant::INTEGER ||
        encoded[position + 1]->type() != DRW_Variant::INTEGER)
      return false;
    const std::uint32_t low =
        static_cast<std::uint32_t>(encoded[position++]->i_val());
    const std::uint32_t high =
        static_cast<std::uint32_t>(encoded[position++]->i_val());
    if (high != 0)
      return false;
    handle = low;
    return true;
  };
  const auto nextDouble = [&encoded](std::size_t &position, double &value) {
    if (position >= encoded.size() || !encoded[position] ||
        encoded[position]->code() != 1040 ||
        encoded[position]->type() != DRW_Variant::DOUBLE ||
        !std::isfinite(encoded[position]->d_val()))
      return false;
    value = encoded[position++]->d_val();
    return true;
  };
  const auto nextString = [&encoded](std::size_t &position,
                                     std::string &value) {
    if (position >= encoded.size() || !encoded[position] ||
        encoded[position]->code() != 1000 ||
        encoded[position]->type() != DRW_Variant::STRING ||
        encoded[position]->content.s == nullptr)
      return false;
    value = *encoded[position++]->content.s;
    return true;
  };

  int schema = 0;
  int hasDataStorage = 0;
  int reactorCount = 0;
  if (!nextInteger(index, 1070, schema) ||
      schema != kInsertAttribMTextCommonSchema ||
      !nextInteger(index, 1070, hasDataStorage) ||
      (hasDataStorage != 0 && hasDataStorage != 1) ||
      !nextInteger(index, 1070, reactorCount) || reactorCount < 0 ||
      reactorCount > kMaxInsertAttribMTextReactors)
    return false;

  decoded.hasDataStorageBinaryData = hasDataStorage != 0;
  decoded.reactorHandles.clear();
  decoded.reactorHandles.reserve(static_cast<std::size_t>(reactorCount));
  for (int i = 0; i < reactorCount; ++i) {
    std::uint32_t handle = 0;
    if (!nextHandle(index, handle))
      return false;
    if (handle != 0)
      decoded.reactorHandles.push_back(handle);
  }
  if (!nextHandle(index, decoded.xDictHandle))
    return false;

  int hasAcDbColor = 0;
  int visible = 0;
  if (!nextInteger(index, 1070, decoded.color) || index >= encoded.size() ||
      !encoded[index] || encoded[index]->code() != 1071 ||
      encoded[index]->type() != DRW_Variant::INTEGER)
    return false;
  decoded.color24 = encoded[index++]->i_val();
  if (!nextString(index, decoded.colorName) || index >= encoded.size() ||
      !encoded[index] || encoded[index]->code() != 1071 ||
      encoded[index]->type() != DRW_Variant::INTEGER)
    return false;
  decoded.transparency = encoded[index++]->i_val();
  if (!nextInteger(index, 1070, hasAcDbColor) ||
      (hasAcDbColor != 0 && hasAcDbColor != 1) ||
      !nextHandle(index, decoded.acDbColorHandle) ||
      !nextDouble(index, decoded.ltypeScale) ||
      !nextString(index, decoded.lineType) ||
      !nextInteger(index, 1070, visible) || (visible != 0 && visible != 1) ||
      !nextInteger(index, 1070, decoded.lineWeight) ||
      index >= encoded.size() || !encoded[index] ||
      encoded[index]->code() != 1071 ||
      encoded[index]->type() != DRW_Variant::INTEGER)
    return false;
  decoded.hasAcDbColorHandle = hasAcDbColor != 0;
  decoded.visible = visible != 0;
  decoded.material = static_cast<std::uint32_t>(encoded[index++]->i_val());
  if (!nextInteger(index, 1070, decoded.shadow) ||
      !nextHandle(index, decoded.shadowHandle) || index >= encoded.size() ||
      !encoded[index] || encoded[index]->code() != 1071 ||
      encoded[index]->type() != DRW_Variant::INTEGER)
    return false;
  decoded.plotStyle = static_cast<std::uint32_t>(encoded[index++]->i_val());
  if (!nextHandle(index, decoded.fullVisualStyleHandle) ||
      !nextHandle(index, decoded.faceVisualStyleHandle) ||
      !nextHandle(index, decoded.edgeVisualStyleHandle) ||
      !nextHandle(index, decoded.layerHandle) ||
      !nextHandle(index, decoded.linetypeHandle))
    return false;
  return index == encoded.size();
}

std::optional<InsertAttribSidecar>
extractInsertAttribSidecar(const RS_Entity *entity) {
  if (entity == nullptr || !entity->hasDrwExtData())
    return std::nullopt;

  InsertAttribSidecar sidecar;
  bool inGroup = false;
  bool inMTextGroup = false;
  bool inMTextCommonGroup = false;
  int seenValues = 0;
  int seenStrings = 0;
  int seenPoints = 0;
  int seenDoubles = 0;
  int mtextSchema = 0;
  int seenMText1070 = 0;
  int seenMText1071 = 0;
  int seenMText1040 = 0;
  int seenMText1010 = 0;
  int seenMTextStrings = 0;
  std::vector<std::shared_ptr<DRW_Variant>> encodedMTextXData;
  int expectedColumnHeights = -1;
  int expectedAnnotativeBytes = -1;
  int seenAnnotativeBytes = 0;
  bool foundMarker = false;
  bool foundMTextMarker = false;
  bool foundMTextXDataMarker = false;
  bool foundMTextCommonMarker = false;
  bool inMTextXDataGroup = false;
  std::vector<std::shared_ptr<DRW_Variant>> encodedMTextCommon;
  for (const auto &value : entity->getDrwExtData()) {
    if (!value)
      continue;
    if (value->code() == 1001) {
      std::string marker;
      if (readXDataString(value.get(), 1001, marker) !=
          XDataReadResult::Valid) {
        inGroup = false;
        inMTextGroup = false;
        inMTextXDataGroup = false;
        inMTextCommonGroup = false;
        continue;
      }
      inGroup = marker == kInsertAttribMarker;
      inMTextGroup = marker == kInsertAttribMTextMarker;
      inMTextXDataGroup = marker == kInsertAttribMTextXDataMarker;
      inMTextCommonGroup = marker == kInsertAttribMTextCommonMarker;
      foundMarker = foundMarker || inGroup;
      foundMTextMarker = foundMTextMarker || inMTextGroup;
      foundMTextXDataMarker = foundMTextXDataMarker || inMTextXDataGroup;
      foundMTextCommonMarker = foundMTextCommonMarker || inMTextCommonGroup;
      continue;
    }
    if (inMTextCommonGroup) {
      encodedMTextCommon.push_back(std::make_shared<DRW_Variant>(*value));
      continue;
    }
    if (inMTextXDataGroup) {
      encodedMTextXData.push_back(std::make_shared<DRW_Variant>(*value));
      continue;
    }
    if (inMTextGroup) {
      if (value->code() == 1070) {
        std::int64_t integerValue = 0;
        if (readXDataInteger(value.get(), 1070, integerValue, false) !=
                XDataReadResult::Valid ||
            !fitsXDataInt32(integerValue)) {
          return std::nullopt;
        }
        const int number = static_cast<int>(integerValue);
        switch (seenMText1070++) {
        case 0:
          mtextSchema = number;
          break;
        case 1:
          // The number of text chunks: the chunks are the strings after the
          // first one.
          break;
        case 2:
          sidecar.mtext.textgen = number;
          break;
        case 3:
          sidecar.mtext.alignH = number;
          break;
        case 4:
          sidecar.mtext.linespacingStyle = number;
          break;
        case 5:
          sidecar.mtext.backgroundFlags = number;
          break;
        case 6:
          sidecar.mtext.r2018IsNotAnnotative = number != 0;
          break;
        case 7:
          sidecar.mtext.r2018Version = number;
          break;
        case 8:
          sidecar.mtext.r2018DefaultFlag = number != 0;
          break;
        case 9:
          sidecar.mtext.r2018Attachment = number;
          break;
        case 10:
          sidecar.mtext.r2018ColumnType = number;
          break;
        case 11:
          sidecar.mtext.r2018ColumnAutoHeight = number != 0;
          break;
        case 12:
          sidecar.mtext.r2018ColumnFlowReversed = number != 0;
          break;
        case 13:
          expectedColumnHeights = number;
          if (number >= 0 && number <= 10000) {
            sidecar.mtext.r2018ColumnHeights.reserve(
                static_cast<std::size_t>(number));
          }
          break;
        case 14:
          expectedAnnotativeBytes = number;
          break;
        case 15:
          sidecar.mtext.annotativeUnknown = number;
          break;
        case 16:
          sidecar.mtext.reallyLocked = number != 0;
          break;
        default:
          if (expectedAnnotativeBytes >= 0 &&
              seenAnnotativeBytes < expectedAnnotativeBytes && number >= 0 &&
              number <= 255) {
            sidecar.mtext.annotativeData.push_back(
                static_cast<std::uint8_t>(number));
            ++seenAnnotativeBytes;
          }
          break;
        }
      } else if (value->code() == 1071) {
        std::int64_t integerValue = 0;
        if (readXDataInteger(value.get(), 1071, integerValue) !=
                XDataReadResult::Valid ||
            integerValue < 0 ||
            static_cast<std::uint64_t>(integerValue) >
                std::numeric_limits<std::uint32_t>::max()) {
          return std::nullopt;
        }
        const std::uint32_t number = static_cast<std::uint32_t>(integerValue);
        switch (seenMText1071++) {
        case 0:
          sidecar.mtext.backgroundColor = static_cast<int>(number);
          break;
        case 1:
          sidecar.mtext.backgroundTransparency = static_cast<int>(number);
          break;
        case 2:
          sidecar.mtext.r2018ColumnCount = static_cast<int>(number);
          break;
        case 3:
          sidecar.mtext.r2018AppIdHandle = number;
          break;
        case 4:
          sidecar.mtext.styleHandle = number;
          break;
        case 5:
          sidecar.mtext.annotativeAppHandle = number;
          break;
        case 6:
          sidecar.mtext.backgroundTrueColor = static_cast<int>(number);
          break;
        default:
          break;
        }
      } else if (value->code() == 1040) {
        double number = 0.0;
        if (readXDataDouble(value.get(), 1040, number) !=
            XDataReadResult::Valid) {
          return std::nullopt;
        }
        switch (seenMText1040++) {
        case 0:
          sidecar.mtext.interlin = number;
          break;
        case 1:
          sidecar.mtext.backgroundScale = number;
          break;
        case 2:
          sidecar.mtext.r2018RectWidth = number;
          break;
        case 3:
          sidecar.mtext.r2018RectHeight = number;
          break;
        case 4:
          sidecar.mtext.r2018ExtentsHeight = number;
          break;
        case 5:
          sidecar.mtext.r2018ExtentsWidth = number;
          break;
        case 6:
          sidecar.mtext.r2018ColumnWidth = number;
          break;
        case 7:
          sidecar.mtext.r2018ColumnGutter = number;
          break;
        case 8:
          sidecar.mtext.originalHeight = number;
          break;
        case 9:
          sidecar.mtext.originalWidth = number;
          break;
        case 10:
          sidecar.mtext.originalAngle = number;
          break;
        case 11:
          sidecar.mtext.originalSpacing = number;
          break;
        default:
          sidecar.mtext.r2018ColumnHeights.push_back(number);
          break;
        }
      } else if (value->code() == 1010 || value->code() == 1011 ||
                 value->code() == 1012) {
        DRW_Coord point;
        if (readXDataCoord(value.get(), value->code(), point) !=
            XDataReadResult::Valid) {
          return std::nullopt;
        }
        switch (seenMText1010++) {
        case 0:
          sidecar.mtext.basePoint = point;
          break;
        case 1:
          sidecar.mtext.secPoint = point;
          break;
        case 2:
          sidecar.mtext.extPoint = point;
          break;
        case 3:
          sidecar.mtext.r2018XAxisDir = point;
          break;
        case 4:
          sidecar.mtext.r2018InsertionPoint = point;
          break;
        case 5:
          sidecar.mtext.originalPosition = point;
          break;
        default:
          break;
        }
      } else if (value->code() == 1000) {
        std::string text;
        if (readXDataString(value.get(), 1000, text) !=
            XDataReadResult::Valid) {
          return std::nullopt;
        }
        if (seenMTextStrings++ == 0)
          sidecar.mtext.originalStyle = text;
        else
          sidecar.mtext.text += text;
      }
      continue;
    }
    if (!inGroup)
      continue;
    if (value->code() == 1070) {
      std::int64_t integerValue = 0;
      if (readXDataInteger(value.get(), 1070, integerValue, false) !=
              XDataReadResult::Valid ||
          !fitsXDataInt32(integerValue)) {
        return std::nullopt;
      }
      const int number = static_cast<int>(integerValue);
      switch (seenValues++) {
      case 0:
        sidecar.ordinal = number;
        break;
      case 1:
        sidecar.flags = number;
        break;
      case 2:
        sidecar.fieldLength = number;
        break;
      case 3:
        sidecar.attVersion = number;
        break;
      case 4:
        sidecar.attributeType = number;
        break;
      case 5:
        sidecar.lockPosition = number != 0;
        break;
      case 6:
        sidecar.textgen = number;
        break;
      case 7:
        sidecar.alignH = number;
        break;
      case 8:
        sidecar.alignV = number;
        break;
      case 9:
        sidecar.recordVisible = number != 0;
        break;
      default:
        break;
      }
    } else if (value->code() == 1000) {
      std::string text;
      if (readXDataString(value.get(), 1000, text) != XDataReadResult::Valid) {
        return std::nullopt;
      }
      if (seenStrings++ == 0)
        sidecar.tag = text;
      else if (seenStrings == 2)
        sidecar.value = text;
    } else if (value->code() >= 1010 && value->code() <= 1012) {
      DRW_Coord point;
      if (readXDataCoord(value.get(), value->code(), point) !=
          XDataReadResult::Valid) {
        return std::nullopt;
      }
      if (value->code() == 1010) {
        sidecar.basePoint = point;
        seenPoints |= 1;
      } else if (value->code() == 1011) {
        sidecar.secPoint = point;
        seenPoints |= 2;
      } else {
        sidecar.extPoint = point;
        seenPoints |= 4;
      }
    } else if (value->code() == 1040) {
      double number = 0.0;
      if (readXDataDouble(value.get(), 1040, number) !=
          XDataReadResult::Valid) {
        return std::nullopt;
      }
      if (seenDoubles++ == 0)
        sidecar.thickness = number;
      else if (seenDoubles == 2)
        sidecar.widthFactor = number;
    }
  }

  sidecar.hasMText =
      foundMTextMarker && mtextSchema == kInsertAttribMTextSchema &&
      expectedColumnHeights >= 0 &&
      static_cast<int>(sidecar.mtext.r2018ColumnHeights.size()) ==
          expectedColumnHeights &&
      expectedAnnotativeBytes >= 0 &&
      static_cast<int>(sidecar.mtext.annotativeData.size()) ==
          expectedAnnotativeBytes &&
      seenMText1040 >= 12 && seenMText1010 >= 6 && seenMTextStrings > 0;
  if (foundMTextMarker && !sidecar.hasMText)
    return std::nullopt;
  if (foundMTextXDataMarker &&
      !decodeInsertAttribMTextXData(encodedMTextXData, sidecar.mtext.xdata))
    return std::nullopt;
  if (foundMTextCommonMarker &&
      !decodeInsertAttribMTextCommon(encodedMTextCommon, sidecar.mtext))
    return std::nullopt;
  // Every value of the main group is always written: one that is missing
  // makes the sidecar unusable.
  if (!foundMarker || sidecar.ordinal < 0 || seenValues < 10 ||
      seenStrings < 2 || seenPoints != 7 || seenDoubles < 2) {
    return std::nullopt;
  }
  return sidecar;
}

} // namespace LC_FilterDxfrwDetail
