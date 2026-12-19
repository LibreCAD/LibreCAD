/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's extended entity data: reading it and the dimension style overrides it carries.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

namespace {

XDataReadResult readXDataBinary(const DRW_Variant *value, int code,
                                const std::vector<std::uint8_t> *&result) {
  if (value == nullptr || value->code() != code)
    return XDataReadResult::Absent;
  if (value->type() != DRW_Variant::BINARY || value->content.b == nullptr)
    return XDataReadResult::Malformed;
  result = value->binary();
  return result == nullptr ? XDataReadResult::Malformed
                           : XDataReadResult::Valid;
}

XDataReadResult readXDataHexString(const DRW_Variant *value, int code,
                                   QByteArray &result) {
  std::string text;
  const XDataReadResult status = readXDataString(value, code, text);
  if (status != XDataReadResult::Valid)
    return status;
  if (text.size() % 2 != 0)
    return XDataReadResult::Malformed;
  for (const unsigned char character : text) {
    if (!std::isxdigit(character))
      return XDataReadResult::Malformed;
  }
  result = QByteArray::fromHex(QByteArray::fromStdString(text));
  return XDataReadResult::Valid;
}

} // namespace

void RS_FilterDXFRW::fillEntityExtData(
    std::vector<std::shared_ptr<DRW_Variant>> &extData,
    LC_ExtEntityData *entityData) {
  const auto appDatas = entityData->getAppData();
  const auto appendAtomic = [&extData](LC_ExtDataTag *tag) {
    if (tag == nullptr || !tag->isAtomic())
      return;
    const auto *variable = tag->var();
    if (variable == nullptr)
      return;

    const int code = variable->getCode();
    extData.push_back(std::make_shared<DRW_Variant>(1070, code));
    if (tag->isBinary()) {
      const QByteArray &bytes = tag->bytes();
      std::vector<std::uint8_t> raw(bytes.size());
      for (int i = 0; i < bytes.size(); ++i)
        raw[i] = static_cast<std::uint8_t>(bytes[i]);
      extData.push_back(std::make_shared<DRW_Variant>(1004, std::move(raw)));
      return;
    }

    switch (variable->getType()) {
    case RS2::VariableInt:
      extData.push_back(
          std::make_shared<DRW_Variant>(1070, variable->getInt()));
      break;
    case RS2::VariableDouble:
      extData.push_back(
          std::make_shared<DRW_Variant>(1040, variable->getDouble()));
      break;
    case RS2::VariableString:
      if (tag->isLayerRef()) {
        extData.push_back(std::make_shared<DRW_Variant>(
            1003, variable->getString().toStdString(), true));
      } else {
        extData.push_back(std::make_shared<DRW_Variant>(
            tag->isRef() ? 1005 : 1003, variable->getString().toStdString()));
      }
      break;
    case RS2::VariableVector: {
      const RS_Vector vec = variable->getVector();
      extData.push_back(std::make_shared<DRW_Variant>(1010, vec.x));
      extData.push_back(std::make_shared<DRW_Variant>(1011, vec.y));
      extData.push_back(std::make_shared<DRW_Variant>(1012, vec.z));
      break;
    }
    case RS2::VariableVoid:
      break;
    }
  };
  const auto appendTags =
      [&appendAtomic, &extData](
          auto &&self, const std::vector<LC_ExtDataTag *> &tags) -> void {
    for (auto *tag : tags) {
      if (tag == nullptr)
        continue;
      if (tag->isAtomic()) {
        appendAtomic(tag);
      } else {
        extData.push_back(std::make_shared<DRW_Variant>(1002, "{"));
        self(self, *tag->list());
        extData.push_back(std::make_shared<DRW_Variant>(1002, "}"));
      }
    }
  };

  for (const auto appData : *appDatas) {
    extData.push_back(std::make_shared<DRW_Variant>(
        1001, appData->getName().toStdString())); // application name
    const auto groups = appData->getGroups();
    for (const auto group : *groups) {
      extData.push_back(std::make_shared<DRW_Variant>(
          1000, group->getName().toStdString()));                  // group name
      extData.push_back(std::make_shared<DRW_Variant>(1002, "{")); // start
      appendTags(appendTags, *group->getTagsList());
      extData.push_back(std::make_shared<DRW_Variant>(1002, "}")); // end
    }
  }
}

// This method is quite generic and may be used for parsing any entity's EED.
// 1002 braces are represented as nested LC_ExtDataTag lists so the structure
// survives a LibreCAD-side clone and a later DXF/DWG write.
LC_ExtEntityData *RS_FilterDXFRW::extractEntityExtData(
    const std::vector<std::shared_ptr<DRW_Variant>> &extData) {
  auto *result = new LC_ExtEntityData();
  LC_ExtDataAppData *currentAppData = nullptr;
  LC_ExtDataGroup *currentGroup = nullptr;

  int currentValType = -1;
  bool expectType = false;
  LC_ExtDataTag *currentList = nullptr;
  std::vector<LC_ExtDataTag *> listParents;
  int controlDepth = 0;
  bool malformedGroup = false;
  const auto discardCurrentGroup = [&]() {
    if (currentAppData == nullptr || currentGroup == nullptr)
      return;
    auto *groups = currentAppData->getGroups();
    const auto it = std::find(groups->begin(), groups->end(), currentGroup);
    if (it != groups->end()) {
      delete *it;
      groups->erase(it);
    }
  };
  const auto resetGroup = [&]() {
    if (malformedGroup || controlDepth != 0)
      discardCurrentGroup();
    currentGroup = nullptr;
    currentList = nullptr;
    listParents.clear();
    currentValType = -1;
    expectType = false;
    controlDepth = 0;
    malformedGroup = false;
  };
  const auto appendValue = [&currentList, &currentGroup, &expectType,
                            &malformedGroup](LC_ExtDataTag *value) {
    if (value == nullptr)
      return;
    if (currentList != nullptr) {
      currentList->add(value);
      expectType = true;
    } else {
      if (currentGroup != nullptr)
        malformedGroup = true;
      delete value;
    }
  };

  for (const auto &v : extData) {
    if (v == nullptr) {
      resetGroup();
      currentAppData = nullptr;
      continue;
    }
    const int code = v->code();
    switch (code) {
    case 1001: {
      std::string applicationName;
      if (readXDataString(v.get(), 1001, applicationName) !=
          XDataReadResult::Valid) {
        resetGroup();
        currentAppData = nullptr;
        break;
      }
      resetGroup();
      currentAppData =
          result->addAppData(QString::fromStdString(applicationName));
      break;
    }
    case 1000: {
      std::string groupName;
      if (readXDataString(v.get(), 1000, groupName) != XDataReadResult::Valid) {
        resetGroup();
        break;
      }
      if (currentAppData != nullptr) {
        resetGroup();
        currentGroup =
            currentAppData->addGroup(QString::fromStdString(groupName));
        currentList = currentGroup->getData();
        listParents.clear();
        currentValType = -1;
        expectType = false;
        controlDepth = 0;
        malformedGroup = false;
      }
      break;
    }
    case 1002: {
      std::string control;
      if (readXDataString(v.get(), 1002, control) != XDataReadResult::Valid ||
          (control != "{" && control != "}")) {
        if (currentGroup != nullptr)
          malformedGroup = true;
        break;
      }
      if (control == "{") {
        if (currentGroup == nullptr || currentList == nullptr) {
          if (currentGroup != nullptr)
            malformedGroup = true;
          break;
        }
        const bool isGroupContainer = controlDepth == 0 &&
                                      listParents.empty() &&
                                      currentList == currentGroup->getData();
        if (isGroupContainer) {
          controlDepth = 1;
        } else if (controlDepth > 0) {
          auto *nested = new LC_ExtDataTag();
          nested->makeList();
          currentList->add(nested);
          listParents.push_back(currentList);
          currentList = nested;
          ++controlDepth;
        } else {
          malformedGroup = true;
          break;
        }
        expectType = true;
      } else {
        if (currentGroup == nullptr || controlDepth <= 0) {
          if (currentGroup != nullptr)
            malformedGroup = true;
          break;
        }
        if (!listParents.empty()) {
          currentList = listParents.back();
          listParents.pop_back();
          --controlDepth;
        } else {
          currentList = nullptr;
          controlDepth = 0;
        }
        expectType = false;
      }
      break;
    }
    case 1003: {
      std::string stringValue;
      if (readXDataString(v.get(), 1003, stringValue) !=
          XDataReadResult::Valid) {
        if (currentGroup != nullptr)
          malformedGroup = true;
        break;
      }
      const QString value = QString::fromStdString(stringValue);
      if (v->isLayerRef()) {
        appendValue(new LC_ExtDataTag(currentValType, value, false, true));
      } else {
        appendValue(new LC_ExtDataTag(currentValType, value));
      }
      break;
    }
    case 1004: {
      const std::vector<std::uint8_t> *bytes = nullptr;
      if (v->type() == DRW_Variant::BINARY &&
          readXDataBinary(v.get(), 1004, bytes) == XDataReadResult::Valid) {
        const QByteArray value(reinterpret_cast<const char *>(bytes->data()),
                               static_cast<int>(bytes->size()));
        appendValue(new LC_ExtDataTag(currentValType, value));
      } else if (v->type() == DRW_Variant::STRING) {
        QByteArray value;
        if (readXDataHexString(v.get(), 1004, value) == XDataReadResult::Valid)
          appendValue(new LC_ExtDataTag(currentValType, value));
        else if (currentGroup != nullptr)
          malformedGroup = true;
      } else if (currentGroup != nullptr) {
        malformedGroup = true;
      }
      break;
    }
    case 1005: {
      std::string stringValue;
      if (readXDataString(v.get(), 1005, stringValue) !=
          XDataReadResult::Valid) {
        if (currentGroup != nullptr)
          malformedGroup = true;
        break;
      }
      appendValue(new LC_ExtDataTag(currentValType,
                                    QString::fromStdString(stringValue), true));
      break;
    }
    case 1010:
    case 1011:
    case 1012:
    case 1013: {
      DRW_Coord coord;
      if (readXDataCoord(v.get(), code, coord) == XDataReadResult::Valid) {
        appendValue(new LC_ExtDataTag(currentValType,
                                      RS_Vector(coord.x, coord.y, coord.z)));
      } else if (currentGroup != nullptr)
        malformedGroup = true;
      break;
    }
    case 1070:
    case 1071: {
      std::int64_t integerValue = 0;
      if (readXDataInteger(v.get(), code, integerValue) !=
              XDataReadResult::Valid ||
          !fitsXDataInt32(integerValue)) {
        if (currentGroup != nullptr)
          malformedGroup = true;
        break;
      }
      const int value = static_cast<int>(integerValue);
      if (expectType) {
        currentValType = value;
        expectType = false;
      } else {
        appendValue(new LC_ExtDataTag(currentValType, value));
      }
      break;
    }
    case 1040:
    case 1041:
    case 1042: {
      double value = 0.0;
      if (readXDataDouble(v.get(), code, value) == XDataReadResult::Valid) {
        appendValue(new LC_ExtDataTag(currentValType, value));
      } else if (currentGroup != nullptr)
        malformedGroup = true;
      break;
    }
    default:
      break;
    }
  }
  resetGroup();
  return result;
}

bool RS_FilterDXFRW::shouldGenerateExtEntityData(const RS_Dimension *entity) {
  // todo - so far, we support only dimension style override as extension data.
  // however, that's logic may be expanded later and store, for example,
  // something like entity-specific meta information or so.
  return entity->getDimStyleOverride() != nullptr;
}

QString RS_FilterDXFRW::toHexStr(const int n) {
  return QString::number(n, 16).toUpper();
}

void RS_FilterDXFRW::addDimStyleOverrideToExtendedData(
    LC_ExtEntityData *extEntityData, LC_DimStyle *styleOverride) {
  if (styleOverride == nullptr) {
    return;
  }
  auto appData = extEntityData->addAppData("ACAD");
  auto group = appData->addGroup("DSTYLE");

  auto arrowhead = styleOverride->arrowhead();
  auto linearFormat = styleOverride->linearFormat();
  auto extensionLine = styleOverride->extensionLine();
  auto dimensionLine = styleOverride->dimensionLine();
  auto text = styleOverride->text();
  auto tolerance = styleOverride->latteralTolerance();
  auto zerosSuppression = styleOverride->zerosSuppression();
  auto scaling = styleOverride->scaling();
  auto roundoff = styleOverride->roundOff();
  auto radial = styleOverride->radial();
  auto angularFormat = styleOverride->angularFormat();
  auto fractions = styleOverride->fractions();
  auto leader = styleOverride->leader();
  auto arc = styleOverride->arc();

  auto savedModificationMode = linearFormat->getModifyCheckMode();
  // here we're interested only in actually modified fields
  styleOverride->setModifyCheckMode(LC_DimStyle::ModificationAware::SET);

  if (linearFormat->checkModifyState(LC_DimStyle::LinearFormat::$DIMPOST)) {
    // $DIMPOST
    group->add(3, linearFormat->prefixOrSuffix());
  }
  if (linearFormat->checkModifyState(LC_DimStyle::LinearFormat::$DIMAPOST)) {
    // $DIMAPOST
    group->add(4, linearFormat->altPrefixOrSuffix());
  }
  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMBLK)) {
    // $DIMBLK
    // fixme - restore after test!
    // group->add(5, arrowhead->sameBlockName());
  }
  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMBLK1)) {
    // $DIMBLK1
    // fixme - restore after test!
    // group->add(6, arrowhead->arrowHeadBlockNameFirst());
  }
  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMBLK2)) {
    // $DIMBLK2
    // fixme - restore after test!
    // group->add(7, arrowhead->arrowHeadBlockNameSecond());
  }
  if (scaling->checkModifyState(LC_DimStyle::Scaling::$DIMSCALE)) {
    // $DIMSCALE
    group->add(40, scaling->scale());
  }
  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMASZ)) {
    // $DIMASZ
    group->add(41, arrowhead->size());
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMEXO)) {
    // $DIMEXO
    group->add(42, extensionLine->distanceFromOriginPoint());
  }
  if (dimensionLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMDLI)) {
    // $DIMDLI
    group->add(43, dimensionLine->baseLineDimLinesSpacing());
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMEXE)) {
    // $DIMEXE
    group->add(44, extensionLine->distanceBeyondDimLine());
  }
  if (roundoff->checkModifyState(LC_DimStyle::LinearRoundOff::$DIMRND)) {
    // $DIMRND
    group->add(45, roundoff->roundTo());
  }
  if (dimensionLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMDLE)) {
    // $DIMDLE
    group->add(46, dimensionLine->distanceBeyondExtLinesForObliqueStroke());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTP)) {
    // $DIMDTP
    group->add(47, tolerance->upperToleranceLimit());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTM)) {
    // $DIMDTM
    group->add(48, tolerance->lowerToleranceLimit());
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMFXL)) {
    // $DIMFXL
    group->add(49, extensionLine->fixedLength());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTXT)) {
    // $DIMTXT
    group->add(140, text->height());
  }
  if (radial->checkModifyState(LC_DimStyle::Radial::$DIMCEN)) {
    // $DIMCEN
    group->add(141, radial->centerCenterMarkOrLineSize());
  }
  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMTSZ)) {
    // $DIMTSZ
    group->add(142, arrowhead->tickSize());
  }
  if (linearFormat->checkModifyState(LC_DimStyle::LinearFormat::$DIMALTF)) {
    // $DIMALTF
    group->add(143, linearFormat->altUnitsMultiplier());
  }
  if (scaling->checkModifyState(LC_DimStyle::Scaling::$DIMLFAC)) {
    // $DIMLFAC
    group->add(144, scaling->linearFactor());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTVP)) {
    // $DIMTVP
    group->add(145, text->verticalDistanceToDimLine());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTFAC)) {
    // $DIMTFAC
    group->add(146, tolerance->heightScaleFactorToDimText());
  }
  if (dimensionLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMGAP)) {
    // $DIMGAP
    group->add(147, dimensionLine->lineGap());
  }
  if (roundoff->checkModifyState(LC_DimStyle::LinearRoundOff::$DIMALTRND)) {
    // $DIMALTRND
    group->add(148, roundoff->altRoundTo());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTFILL)) {
    // $DIMTFILL
    group->add(69, text->backgroundFillMode());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTFILLCLR)) {
    // $DIMTFILLCLR
    int colorRgb;
    int colorNumber =
        LC_ColorNumbers::colorToNumber(text->explicitBackgroundFillColor(), &colorRgb);
    group->add(70, colorNumber);
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTOL)) {
    // $DIMTOL
    group->add(71, tolerance->isAppendTolerancesToDimText() ? 1 : 0);
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMLIM)) {
    // $DIMLIM
    group->add(72, tolerance->isLimitsGeneratedAsDefaultText() ? 1 : 0);
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTIH)) {
    // $DIMTIH
    group->add(73, text->orientationInside());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTOH)) {
    // $DIMTOH
    group->add(74, text->orientationOutside());
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMSE1)) {
    // $DIMSE1
    group->add(75, extensionLine->suppressFirstLine());
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMSE2)) {
    // $DIMSE2
    group->add(76, extensionLine->suppressSecondLine());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTAD)) {
    // $DIMTAD
    group->add(77, text->verticalPositioning());
  }
  if (zerosSuppression->checkModifyState(
          LC_DimStyle::ZerosSuppression::$DIMZIN)) {
    // $DIMZIN
    group->add(78, zerosSuppression->linearRaw());
  }
  if (zerosSuppression->checkModifyState(
          LC_DimStyle::ZerosSuppression::$DIMAZIN)) {
    // $DIMAZIN
    group->add(79, zerosSuppression->angularRaw());
  }
  if (arc->checkModifyState(LC_DimStyle::Arc::$DIMARCSYM)) {
    // $DIMARCSYM
    group->add(90, arc->arcSymbolPosition());
  }
  if (linearFormat->checkModifyState(LC_DimStyle::LinearFormat::$DIMALT)) {
    // $DIMALT
    group->add(170, linearFormat->alternateUnits());
  }
  if (linearFormat->checkModifyState(LC_DimStyle::LinearFormat::$DIMALTD)) {
    // $DIMALTD
    group->add(171, linearFormat->altDecimalPlaces());
  }
  if (dimensionLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMTOFL)) {
    // $DIMTOFL
    group->add(172, dimensionLine->drawPolicyForOutsideText());
  }
  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMSAH)) {
    // $DIMSAH
    group->add(173,
               arrowhead->isUseSeparateArrowHeads()); // fixme - check value
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTIX)) {
    // $DIMTIX
    group->add(174, text->extLinesRelativePlacement());
  }
  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMSOXD)) {
    // $DIMSOXD
    group->add(175, arrowhead->suppression()); // fixme - check value
  }
  if (dimensionLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMCLRD)) {
    // $DIMCLRD
    int colorRgb;
    int colorNumber = LC_ColorNumbers::colorToNumber(dimensionLine->color(), &colorRgb);
    group->add(176, colorNumber);
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMCLRE)) {
    // $DIMCLRE
    int colorRgb;
    int color = LC_ColorNumbers::colorToNumber(extensionLine->color(), &colorRgb);
    group->add(177, color);
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMCLRT)) {
    // $DIMCLRT
    int colorRgb;
    int colorNumber = LC_ColorNumbers::colorToNumber(text->color(), &colorRgb);
    group->add(178, colorNumber);
  }
  if (angularFormat->checkModifyState(LC_DimStyle::AngularFormat::$DIMADEC)) {
    // $DIMADEC
    group->add(179, angularFormat->decimalPlaces());
  }
  // case 270: // fixme - sand - obsolete DIMUNIT
  // result->linearFormat()->setUDecimalPlaces(var->getInt());
  // dimunit = reader->getInt32();
  // add("$DIMUNIT", code, dimunit);
  // break;
  if (linearFormat->checkModifyState(LC_DimStyle::LinearFormat::$DIMDEC)) {
    // $DIMDEC
    group->add(271, linearFormat->decimalPlaces());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTDEC)) {
    // $DIMTDEC
    group->add(272, tolerance->decimalPlaces());
  }
  if (linearFormat->checkModifyState(LC_DimStyle::LinearFormat::$DIMALTU)) {
    // $DIMALTU
    group->add(273, linearFormat->altFormat());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMALTTD)) {
    // $DIMALTTD
    group->add(274, tolerance->decimalPlacesAltDim());
  }
  if (angularFormat->checkModifyState(LC_DimStyle::AngularFormat::$DIMAUNIT)) {
    // $DIMAUNIT
    group->add(275, angularFormat->format());
  }
  if (fractions->checkModifyState(LC_DimStyle::Fractions::$DIMFRAC)) {
    // $DIMFRAC
    group->add(276, fractions->style());
  }
  if (linearFormat->checkModifyState(LC_DimStyle::LinearFormat::$DIMLUNIT)) {
    // $DIMLUNIT
    group->add(277, linearFormat->formatRaw());
  }
  if (linearFormat->checkModifyState(LC_DimStyle::LinearFormat::$DIMSEP)) {
    // $DIMDSEP
    group->add(278, linearFormat->decimalFormatSeparatorChar());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTMOVE)) {
    // $DIMTMOVE
    group->add(279, text->positionMovementPolicy());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMJUST)) {
    // $DIMJUST
    group->add(280, text->horizontalPositioning());
  }
  if (dimensionLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMSD1)) {
    // $DIMSD1
    group->add(281, dimensionLine->suppressFirstLine());
  }
  if (dimensionLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMSD2)) {
    // $DIMSD2
    group->add(282, dimensionLine->suppressSecondLine());
  }
  if (tolerance->checkModifyState(LC_DimStyle::LatteralTolerance::$DIMTOLJ)) {
    // $DIMTOLJ
    group->add(283, tolerance->verticalJustification());
  }
  if (zerosSuppression->checkModifyState(
          LC_DimStyle::ZerosSuppression::$DIMTZIN)) {
    // $DIMTZIN
    group->add(284, zerosSuppression->toleranceRaw());
  }
  if (zerosSuppression->checkModifyState(
          LC_DimStyle::ZerosSuppression::$DIMALTZ)) {
    // $DIMALTZ
    group->add(285, zerosSuppression->altLinearRaw());
  }
  if (zerosSuppression->checkModifyState(
          LC_DimStyle::ZerosSuppression::$DIMALTTZ)) {
    // $DIMALTTZ
    group->add(286, zerosSuppression->altToleranceRaw());
  }
  // case 287: // fixme - DIMFIT
  //  dimfit = reader->getInt32();
  //  add("$DIMFIT", code, dimfit);
  if (text->checkModifyState(LC_DimStyle::Text::$DIMUPT)) {
    // $DIMUPT
    group->add(288, text->cursorControlPolicy());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMATFIT)) {
    // $DIMATFIT
    group->add(289, text->unsufficientSpacePolicy());
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMFXLON)) {
    // $DIMFXLON
    group->add(290, extensionLine->hasFixedLength() ? 1 : 0); // fixme - check
  }
  if (dimStyleTargetVersion() >= DRW::AC1024 &&
      text->checkModifyState(LC_DimStyle::Text::$DIMTXTDIRECTION)) {
    // $DIMTXTDIRECTION
    group->add(295, text->readingDirection());
  }
  if (text->checkModifyState(LC_DimStyle::Text::$DIMTXSTY)) {
    // $DIMTXSTY
    group->add(340, text->style()); // fixme - ref to style?
  }
  if (leader->checkModifyState(LC_DimStyle::Leader::$DIMLDRBLK)) {
    // DIMLDRBLK
    auto blockName = leader->arrowBlockName();
    if (!blockName.isEmpty()) {
      auto blkName = blockName.toStdString();
      std::uint32_t blkHandle =
          m_dxfW != nullptr ? m_dxfW->getBlockRecordHandleToWrite(blkName)
                            : DRW::NoHandle;
      if (blkHandle != DRW::NoHandle) {
        group->addRef(341, toHexStr(blkHandle));
      }
    }
  }
  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMBLK)) {
    //$DIMBLK
    auto blockName = arrowhead->sameBlockName();
    if (!blockName.isEmpty()) {
      auto blkName = blockName.toStdString();
      std::uint32_t blkHandle =
          m_dxfW != nullptr ? m_dxfW->getBlockRecordHandleToWrite(blkName)
                            : DRW::NoHandle;
      if (blkHandle != DRW::NoHandle) {
        group->addRef(342, toHexStr(blkHandle));
      }
    }
  }
  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMBLK1)) {
    //$DIMBLK1
    auto blockName = arrowhead->arrowHeadBlockNameFirst();
    if (!blockName.isEmpty()) {
      auto blkName = blockName.toStdString();
      std::uint32_t blkHandle =
          m_dxfW != nullptr ? m_dxfW->getBlockRecordHandleToWrite(blkName)
                            : DRW::NoHandle;
      if (blkHandle != DRW::NoHandle) {
        group->addRef(343, toHexStr(blkHandle));
      }
    }
  }

  if (arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMBLK2)) {
    //$DIMBLK2
    auto blockName = arrowhead->arrowHeadBlockNameSecond();
    if (!blockName.isEmpty()) {
      auto blkName = blockName.toStdString();
      std::uint32_t blkHandle =
          m_dxfW != nullptr ? m_dxfW->getBlockRecordHandleToWrite(blkName)
                            : DRW::NoHandle;
      if (blkHandle != DRW::NoHandle) {
        group->addRef(344, toHexStr(blkHandle));
      }
    }
  }
  /*
                      // case 345: // codes///
                      // fixme - may this code be used for DIMLDRBLK?
                      //      dimblk2 = reader->getUtf8String();
                      //      add("$DIMBLK2", code, dimblk2);
                      //      break;
       */

  if (dimensionLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMLTYPE)) {
    // $DIMLTYPE
    std::uint32_t lineTypeHandle =
        findLineTypeHandleToWrite(dimensionLine->lineTypeName());
    if (lineTypeHandle != DRW::NoHandle) {
      auto handleStr = toHexStr(lineTypeHandle);
      group->addRef(345, handleStr);
    }
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMLTEX1)) {
    // $DIMLTEX1
    std::uint32_t lineTypeHandle =
        findLineTypeHandleToWrite(extensionLine->lineTypeFirstRaw());
    if (lineTypeHandle != DRW::NoHandle) {
      auto handleStr = toHexStr(lineTypeHandle);
      group->addRef(347, handleStr);
    }
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMLTEX2)) {
    // $DIMLTEX2
    std::uint32_t lineTypeHandle =
        findLineTypeHandleToWrite(extensionLine->lineTypeSecondRaw());
    if (lineTypeHandle != DRW::NoHandle) {
      auto handleStr = toHexStr(lineTypeHandle);
      group->addRef(348, handleStr);
    }
  }
  if (dimensionLine->checkModifyState(LC_DimStyle::DimensionLine::$DIMLWD)) {
    // $DIMLWD
    auto lineWidth = dimensionLine->lineWidth();
    int lw = RS2::lineWidth2dxfInt(lineWidth);
    group->add(371, lw);
  }
  if (extensionLine->checkModifyState(LC_DimStyle::ExtensionLine::$DIMLWE)) {
    // $DIMLWE
    auto lineWidth = extensionLine->lineWidth();
    int lw = RS2::lineWidth2dxfInt(lineWidth);
    group->add(372, lw);
  }

  styleOverride->setModifyCheckMode(savedModificationMode);
}

RS_FilterDXFRW::DimStyleOverrideParseResult
RS_FilterDXFRW::parseDimStyleOverride(
    const LC_ExtEntityData *extEntityData,
    std::unique_ptr<LC_DimStyle> &parsedOverride) const {
  parsedOverride.reset();
  if (extEntityData == nullptr)
    return DimStyleOverrideParseResult::Absent;

  auto *dimStyleGroup = extEntityData->getGroupByName("ACAD", "DSTYLE");
  if (dimStyleGroup == nullptr)
    return DimStyleOverrideParseResult::Absent;

  auto *dimStyleVariables = dimStyleGroup->getTagsList();
  if (dimStyleVariables == nullptr || dimStyleVariables->empty())
    return DimStyleOverrideParseResult::Absent;

  auto result = std::make_unique<LC_DimStyle>();
  auto arrowhead = result->arrowhead();
  auto linearFormat = result->linearFormat();
  auto extensionLine = result->extensionLine();
  auto dimensionLine = result->dimensionLine();
  auto text = result->text();
  auto tolerance = result->latteralTolerance();
  auto zerosSuppression = result->zerosSuppression();
  auto arc = result->arc();

  result->setModifyCheckMode(LC_DimStyle::ModificationAware::ALL);
  // DSTYLE names a linetype by the hex handle of its LTYPE record.
  const auto lineTypeNameForHex = [this](const QString &hex) {
    bool ok = false;
    const std::uint32_t handle = hex.toUInt(&ok, 16);
    return ok ? lineTypeNameForHandle(m_graphic, handle) : QString{};
  };
  bool directionSeen = false;
  int directionValue = 0;
  const auto count = dimStyleVariables->size();
  for (size_t i = 0; i < count; i++) {
    LC_ExtDataTag *tag = dimStyleVariables->at(i);
    if (tag == nullptr || !tag->isAtomic() || tag->var() == nullptr)
      return DimStyleOverrideParseResult::Malformed;
    RS_Variable *var = tag->var();
    int code = var->getCode();

    switch (code) {
    case 105:
      // handle = reader->getHandleString();
      break;
    case 3: // "$DIMPOST"
      linearFormat->setPrefixOrSuffix(var->getString());
      break;
    case 4: // "$DIMAPOST"
      linearFormat->setAltPrefixOrSuffix(var->getString());
      break;
    case 5: // $DIMBLK
      arrowhead->setSameBlockName(var->getString());
      break;
    case 6: // "$DIMBLK1"
      arrowhead->setArrowHeadBlockNameFirst(var->getString());
      break;
    case 7: // "$DIMBLK2"
      arrowhead->setArrowHeadBlockNameSecond(var->getString());
      break;
    case 40: // "$DIMSCALE"
      result->scaling()->setScale(var->getDouble());
      break;
    case 41: // "$DIMASZ"
      arrowhead->setSize(var->getDouble());
      break;
    case 42: // "$DIMEXO"
      extensionLine->setDistanceFromOriginPoint(var->getDouble());
      break;
    case 43: //"$DIMDLI"
      dimensionLine->setBaselineDimLinesSpacing(var->getDouble());
      break;
    case 44: //"$DIMEXE"
      extensionLine->setDistanceBeyondDimLine(var->getDouble());
      break;
    case 45: //$DIMRND
      result->roundOff()->setRoundToValue(var->getDouble());
      break;
    case 46: //$DIMDLE
      dimensionLine->setDistanceBeyondExtLinesForObliqueStroke(
          var->getDouble());
      break;
    case 47: //"$DIMTP"
      tolerance->setUpperToleranceLimit(var->getDouble());
      break;
    case 48: //"$DIMTM"
      tolerance->setLowerToleranceLimit(var->getDouble());
      break;
    case 49: //"$DIMFXL"
      extensionLine->setFixedLength(var->getDouble());
      break;
    case 140: // "$DIMTXT"
      text->setHeight(var->getDouble());
      break;
    case 141: // "$DIMCEN"
      result->radial()->setCenterMarkOrLineSize(var->getDouble());
      break;
    case 142: //"$DIMTSZ"
      arrowhead->setTickSize(var->getDouble());
      break;
    case 143: //"$DIMALTF"
      linearFormat->setAltUnitsMultiplier(var->getDouble());
      break;
    case 144: //"$DIMLFAC"
      result->scaling()->setLinearFactor(var->getDouble());
      break;
    case 145: //"$DIMTVP"
      text->setVerticalDistanceToDimLine(var->getDouble());
      break;
    case 146: //"$DIMTFAC"
      tolerance->setHeightScaleFactorToDimText(var->getDouble());
      break;
    case 147: //"$DIMGAP"
      dimensionLine->setLineGap(var->getDouble());
      break;
    case 148: //"$DIMALTRND"
      result->roundOff()->setAltRoundToValue(var->getDouble());
      break;
    case 69: // "$DIMTFILL"
      text->setBackgroundFillModeRaw(var->getInt());
      break;
    case 70: {
      //"$DIMTFILLCLR"
      RS_Color fillClr = LC_ColorNumbers::numberToColor(var->getInt());
      text->setExplicitBackgroundFillColor(fillClr);
      break;
    }
    case 71: // "$DIMTOL"
      tolerance->setAppendTolerancesToDimText(var->getInt() ==
                                              1); // fixme - review
      break;
    case 72: //"$DIMLIM"
      tolerance->setLimitsAreGeneratedAsDefaultText(var->getInt() ==
                                                    1); // fixme - review
      break;
    case 73: //"$DIMTIH"
      text->setOrientationInsideRaw(var->getInt());
      break;
    case 74: //"$DIMTOH"
      text->setOrientationOutsideRaw(var->getInt());
      break;
    case 75: //"$DIMSE1"
      extensionLine->setSuppressFirstRaw(var->getInt());
      break;
    case 76: //"$DIMSE2"
      extensionLine->setSuppressSecondRaw(var->getInt());
      break;
    case 77: //"$DIMTAD"
      text->setVerticalPositioningRaw(var->getInt());
      break;
    case 78: // "$DIMZIN"
      zerosSuppression->setLinearRaw(var->getInt());
      break;
    case 79: //"$DIMAZIN"
      zerosSuppression->setAngularRaw(var->getInt());
      break;
    case 170: //"$DIMALT"
      linearFormat->setAlternateUnitsRaw(var->getInt());
      break;
    case 171: //"$DIMALTD"
      linearFormat->setAltDecimalPlaces(var->getInt());
      break;
    case 172: //"$DIMTOFL"
      dimensionLine->setDrawPolicyForOutsideTextRaw(var->getInt());
      break;
    case 173:                                             //"$DIMSAH"
      arrowhead->setUseSeparateArrowHeads(var->getInt()); // fixme - check value
      break;
    case 174: // "$DIMTIX"
      text->setExtLinesRelativePlacementRaw(var->getInt());
      break;
    case 175:                                       //"$DIMSOXD"
      arrowhead->setSuppressionsRaw(var->getInt()); // fixme - check value
      break;
    case 176: {
      //"$DIMCLRD"
      RS_Color color = LC_ColorNumbers::numberToColor(var->getInt());
      dimensionLine->setColor(color);
      break;
    }
    case 177: {
      //"$DIMCLRE"
      RS_Color color = LC_ColorNumbers::numberToColor(var->getInt());
      extensionLine->setColor(color);
      break;
    }
    case 178: {
      //"$DIMCLRT"
      RS_Color color = LC_ColorNumbers::numberToColor(var->getInt());
      text->setColor(color);
      break;
    }
    case 179: //"$DIMADEC"
      result->angularFormat()->setDecimalPlaces(var->getInt());
      break;
    case 270: // fixme - sand - obsolete DIMUNIT
      // result->linearFormat()->setUDecimalPlaces(var->getInt());
      // dimunit = reader->getInt32();
      // add("$DIMUNIT", code, dimunit);
      break;
    case 271: //"$DIMDEC"
      linearFormat->setDecimalPlaces(var->getInt());
      break;
    case 272: //"$DIMTDEC"
      tolerance->setDecimalPlaces(var->getInt());
      break;
    case 273: //"$DIMALTU"
      linearFormat->setAltFormatRaw(var->getInt());
      break;
    case 274: // "$DIMALTTD"
      tolerance->setDecimalPlacesAltDim(var->getInt());
      break;
    case 275: //"$DIMAUNIT"
      result->angularFormat()->setFormatRaw(var->getInt());
      break;
    case 276: // "$DIMFRAC"
      result->fractions()->setStyleRaw(var->getInt());
      break;
    case 277: // "$DIMLUNIT"
      linearFormat->setFormatRaw(var->getInt());
      break;
    case 278: //"$DIMDSEP"
      linearFormat->setDecimalFormatSeparatorChar(var->getInt());
      break;
    case 279: // "$DIMTMOVE"
      text->setPositionMovementPolicyRaw(var->getInt());
      break;
    case 280: // "$DIMJUST"
      text->setHorizontalPositioningRaw(var->getInt());
      break;
    case 281: // "$DIMSD1"
      dimensionLine->setSuppressFirstLineRaw(var->getInt());
      break;
    case 282: // "$DIMSD2"
      dimensionLine->setSuppressSecondLineRaw(var->getInt());
      break;
    case 283: // "$DIMTOLJ"
      tolerance->setVerticalJustificationRaw(var->getInt());
      break;
    case 284: // "$DIMTZIN"
      zerosSuppression->setToleranceRaw(var->getInt());
      break;
    case 285: // "$DIMALTZ"
      zerosSuppression->setAltLinearRaw(var->getInt());
      break;
    case 286: //"$DIMALTTZ"
      zerosSuppression->setAltToleranceRaw(var->getInt());
      break;
    case 287: // fixme - DIMFIT
      // dimfit = reader->getInt32();
      // add("$DIMFIT", code, dimfit);
      break;
    case 288: // "$DIMUPT"
      text->setCursorControlPolicyRaw(var->getInt());
      break;
    case 289: //"$DIMATFIT"
      text->setUnsufficientSpacePolicyRaw(var->getInt());
      break;
    case 290:                                          // "$DIMFXLON"
      extensionLine->setHasFixedLength(var->getInt()); // fixme - check
      break;
    case 292:   // Legacy LibreCAD compatibility spelling.
    case 294:   // LibreDWG compatibility spelling.
    case 295: { // "$DIMTXTDIRECTION"
      if (var->getType() != RS2::VariableInt)
        return DimStyleOverrideParseResult::Malformed;
      const int value = var->getInt();
      if (value < 0 || value > 1 || (directionSeen && directionValue != value))
        return DimStyleOverrideParseResult::Malformed;
      directionSeen = true;
      directionValue = value;
      text->setReadingDirection(
          static_cast<LC_DimStyle::Text::TextDirection>(value));
      break;
    }
    case 340: // "$DIMTXSTY"
    {
      auto dimtxsty = var->getString();
      prepareTextStyleName(dimtxsty);
      text->setStyle(dimtxsty); // fixme - ref to style?
      // fixme - ref to style?
      break;
    }
    case 341: {
      // "_$DIMLDRBLK"
      QString refHandleStr = var->getString();
      bool ok;
      int refHandle = refHandleStr.toInt(&ok, 16);
      if (ok) {
        QString blockName;
        ok = resolveBlockNameByHandle(refHandle, blockName);
        if (ok) {
          result->leader()->setArrowBlockName(blockName);
        }
      } else {
        // the string is not handle, but a direct name of the block.
        // fixme - DIMLDRBLK reading!
        // This is workaround for referring leader by name, not by block ref...
        // however, it may be not ACad compatible..
        // if (LC_DimArrowRegistry::isStandardBlockName(refHandleStr)) {
        // result->leader()->setArrowBlockName(refHandleStr);
        // }
      }
      break;
    }
    case 342: {
      // "_$DIMBLK"
      QString refHandleStr = var->getString();
      bool ok;
      int refHandle = refHandleStr.toInt(&ok, 16);
      if (ok) {
        QString blockName;
        ok = resolveBlockNameByHandle(refHandle, blockName);
        if (ok) {
          arrowhead->setSameBlockName(blockName);
        }
      }
      break;
    }
    case 343: {
      // "_$DIMBLK1"
      QString refHandleStr = var->getString();
      bool ok;
      int refHandle = refHandleStr.toInt(&ok, 16);
      if (ok) {
        QString blockName;
        ok = resolveBlockNameByHandle(refHandle, blockName);
        if (ok) {
          arrowhead->setArrowHeadBlockNameFirst(blockName);
        }
      }
      break;
    }
    case 344: {
      // "_$DIMBLK2"
      QString refHandleStr = var->getString();
      bool ok;
      int refHandle = refHandleStr.toInt(&ok, 16);
      if (ok) {
        QString blockName;
        ok = resolveBlockNameByHandle(refHandle, blockName);
        if (ok) {
          arrowhead->setArrowHeadBlockNameSecond(blockName);
        }
      }
      break;
    }
    // case 345: // codes///
    // fixme - may this code be used for DIMLDRBLK?
    //      dimblk2 = reader->getUtf8String();
    //      add("$DIMBLK2", code, dimblk2);
    //      break;
    case 345: {
      // "$DIMLTYPE"
      const QString name = lineTypeNameForHex(var->getString());
      if (!name.isEmpty()) {
        dimensionLine->setLineType(name);
      }
      break;
    }
    case 347: {
      // "$DIMLTEX1"
      const QString name = lineTypeNameForHex(var->getString());
      if (!name.isEmpty()) {
        extensionLine->setLineTypeFirst(name);
      }
      break;
    }
    case 348: {
      // "$DIMLTEX2"
      const QString name = lineTypeNameForHex(var->getString());
      if (!name.isEmpty()) {
        extensionLine->setLineTypeSecond(name);
      }
      break;
    }
    case 371: // "$DIMLWD"
      dimensionLine->setLineWidthRaw(var->getInt());
      break;
    case 372: //"$DIMLWE"
      extensionLine->setLineWidthRaw(var->getInt());
      break;
    case 90: //"$DIMARCSYM"
      arc->setArcSymbolPositionRaw(var->getInt());
      break;
    default:
      break;
    }
  }

  // workaround for AutoCAD - it seems that later versions ignores DIMSAH and
  // consider blocks for arrowhead to be different if individual arrows are
  // different. So we set the flag manually fixme - check whether given
  // condition is enough for properly setting the flag
  result->setModifyCheckMode(LC_DimStyle::ModificationAware::SET);
  if (!arrowhead->checkModifyState(LC_DimStyle::Arrowhead::$DIMSAH)) {
    if (arrowhead->sameBlockName().isEmpty() &&
        (arrowhead->arrowHeadBlockNameFirst() !=
         arrowhead->arrowHeadBlockNameSecond())) {
      arrowhead->setUseSeparateArrowHeads(true);
    }
  }

  parsedOverride = std::move(result);
  return DimStyleOverrideParseResult::Valid;
}
