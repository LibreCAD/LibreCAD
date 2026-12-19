/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's import of table records, blocks and external references, and of dimension styles.

#include "lc_filterdxfrwdetail.h"

using namespace LC_FilterDxfrwDetail;

namespace {

DRW_Variant *checkedDimStyleVariable(const DRW_Dimstyle &style,
                                     const char *key) {
  static const std::map<std::string, DRW_Variant::TYPE> expectedTypes = {
      {"$DIMBLK", DRW_Variant::STRING},
      {"$DIMBLK1", DRW_Variant::STRING},
      {"$DIMBLK2", DRW_Variant::STRING},
      {"$DIMLTEX1", DRW_Variant::STRING},
      {"$DIMLTEX2", DRW_Variant::STRING},
      {"$DIMLTYPE", DRW_Variant::STRING},
      {"$DIMTXSTY", DRW_Variant::STRING},
      {"$DIMPOST", DRW_Variant::STRING},
      {"$DIMAPOST", DRW_Variant::STRING},
      {"$DIMLDRBLK", DRW_Variant::STRING},
      {"$DIMASZ", DRW_Variant::DOUBLE},
      {"$DIMTSZ", DRW_Variant::DOUBLE},
      {"$DIMSCALE", DRW_Variant::DOUBLE},
      {"$DIMLFAC", DRW_Variant::DOUBLE},
      {"$DIMEXO", DRW_Variant::DOUBLE},
      {"$DIMEXE", DRW_Variant::DOUBLE},
      {"$DIMFXL", DRW_Variant::DOUBLE},
      {"$DIMDLE", DRW_Variant::DOUBLE},
      {"$DIMDLI", DRW_Variant::DOUBLE},
      {"$DIMGAP", DRW_Variant::DOUBLE},
      {"$DIMTXT", DRW_Variant::DOUBLE},
      {"$DIMTVP", DRW_Variant::DOUBLE},
      {"$DIMALTF", DRW_Variant::DOUBLE},
      {"$DIMRND", DRW_Variant::DOUBLE},
      {"$DIMALTRND", DRW_Variant::DOUBLE},
      {"$DIMCEN", DRW_Variant::DOUBLE},
      {"$DIMTM", DRW_Variant::DOUBLE},
      {"$DIMTP", DRW_Variant::DOUBLE},
      {"$DIMTFAC", DRW_Variant::DOUBLE},
      {"$DIMSAH", DRW_Variant::INTEGER},
      {"$DIMSOXD", DRW_Variant::INTEGER},
      {"$DIMFXLON", DRW_Variant::INTEGER},
      {"$DIMLWE", DRW_Variant::INTEGER},
      {"$DIMCLRE", DRW_Variant::INTEGER},
      {"$DIMSE1", DRW_Variant::INTEGER},
      {"$DIMSE2", DRW_Variant::INTEGER},
      {"$DIMLWD", DRW_Variant::INTEGER},
      {"$DIMCLRD", DRW_Variant::INTEGER},
      {"$DIMSD1", DRW_Variant::INTEGER},
      {"$DIMSD2", DRW_Variant::INTEGER},
      {"$DIMTOFL", DRW_Variant::INTEGER},
      {"$DIMTOH", DRW_Variant::INTEGER},
      {"$DIMTIH", DRW_Variant::INTEGER},
      {"$DIMJUST", DRW_Variant::INTEGER},
      {"$DIMCLRT", DRW_Variant::INTEGER},
      {"$DIMTAD", DRW_Variant::INTEGER},
      {"$DIMTIX", DRW_Variant::INTEGER},
      {"$DIMTFILL", DRW_Variant::INTEGER},
      {"$DIMTFILLCLR", DRW_Variant::INTEGER},
      {"$DIMTXTDIRECTION", DRW_Variant::INTEGER},
      {"$DIMUPT", DRW_Variant::INTEGER},
      {"$DIMTMOVE", DRW_Variant::INTEGER},
      {"$DIMATFIT", DRW_Variant::INTEGER},
      {"$DIMZIN", DRW_Variant::INTEGER},
      {"$DIMAZIN", DRW_Variant::INTEGER},
      {"$DIMTZIN", DRW_Variant::INTEGER},
      {"$DIMALTZ", DRW_Variant::INTEGER},
      {"$DIMALTTZ", DRW_Variant::INTEGER},
      {"$DIMLUNIT", DRW_Variant::INTEGER},
      {"$DIMDSEP", DRW_Variant::INTEGER},
      {"$DIMDEC", DRW_Variant::INTEGER},
      {"$DIMALT", DRW_Variant::INTEGER},
      {"$DIMALTU", DRW_Variant::INTEGER},
      {"$DIMALTD", DRW_Variant::INTEGER},
      {"$DIMAUNIT", DRW_Variant::INTEGER},
      {"$DIMADEC", DRW_Variant::INTEGER},
      {"$DIMFRAC", DRW_Variant::INTEGER},
      {"$DIMTDEC", DRW_Variant::INTEGER},
      {"$DIMALTTD", DRW_Variant::INTEGER},
      {"$DIMTOL", DRW_Variant::INTEGER},
      {"$DIMTOLJ", DRW_Variant::INTEGER},
      {"$DIMLIM", DRW_Variant::INTEGER},
      {"$DIMARCSYM", DRW_Variant::INTEGER}};
  if (key == nullptr)
    return nullptr;
  const auto expected = expectedTypes.find(key);
  if (expected == expectedTypes.end())
    return nullptr;
  DRW_Variant *value = style.get(key);
  if (value == nullptr || value->type() != expected->second)
    return nullptr;
  if (value->type() == DRW_Variant::STRING)
    return value->content.s == nullptr ? nullptr : value;
  if (value->type() == DRW_Variant::DOUBLE)
    return std::isfinite(value->d_val()) ? value : nullptr;
  return value;
}

bool layerExtStringEmpty(const DRW_Variant *v) {
  if (v == nullptr || v->type() != DRW_Variant::STRING)
    return false;
  return v->content.s == nullptr || v->content.s->empty();
}

// AutoCAD AEC layer-standard marker: APPID + two empty UTF-16 strings, no
// actionable LibreCAD semantics.
bool isAcAecLayerStandardMarker(const std::vector<DRW_Variant *> &extData,
                                std::size_t appBlockStart) {
  if (appBlockStart >= extData.size())
    return false;
  const QString app = layerExtAppName(extData[appBlockStart]);
  if (!app.compare(QLatin1String("AcAecLayerStandard"), Qt::CaseInsensitive))
    ;
  else if (app.startsWith(QLatin1String("AcAec"), Qt::CaseInsensitive) &&
           app.endsWith(QLatin1String("LayerStandard"), Qt::CaseInsensitive))
    ;
  else
    return false;

  std::size_t idx = appBlockStart + 1;
  int emptyStrings = 0;
  while (idx < extData.size() && emptyStrings < 2) {
    const DRW_Variant *v = extData[idx];
    if (v == nullptr)
      return false;
    if (v->code() == 1000) {
      if (!layerExtStringEmpty(v))
        return false;
      ++emptyStrings;
      ++idx;
      continue;
    }
    if (v->code() == 1002 && v->type() == DRW_Variant::STRING &&
        v->content.s != nullptr &&
        (*v->content.s == "{" || *v->content.s == "}")) {
      ++idx;
      continue;
    }
    break;
  }
  return emptyStrings == 2;
}

bool isIgnorableLayerExtData(const std::vector<DRW_Variant *> &extData) {
  if (extData.empty())
    return true;
  for (std::size_t i = 0; i < extData.size();) {
    if (extData[i] == nullptr || extData[i]->code() != 1001)
      return false;
    if (layerExtAppName(extData[i])
            .compare(QLatin1String("LibreCad"), Qt::CaseInsensitive) == 0) {
      return false;
    }
    if (isAcAecLayerStandardMarker(extData, i)) {
      std::size_t idx = i + 1;
      int emptyStrings = 0;
      while (idx < extData.size() && emptyStrings < 2) {
        const DRW_Variant *v = extData[idx];
        if (v != nullptr && v->code() == 1000) {
          ++emptyStrings;
          ++idx;
        } else if (v != nullptr && v->code() == 1002) {
          ++idx;
        } else {
          break;
        }
      }
      i = idx;
      continue;
    }
    return false;
  }
  return true;
}

} // namespace

void RS_FilterDXFRW::addLayer(const DRW_Layer &data) {
  RS_DEBUG->print("RS_FilterDXF::addLayer");
  RS_DEBUG->print("  adding layer: %s", data.name.c_str());

  RS_DEBUG->print("RS_FilterDXF::addLayer: creating layer");

  QString name = QString::fromUtf8(data.name.c_str());
  const QString key = name.normalized(QString::NormalizationForm_C);
  if (name != "0") {
    auto cached = m_importLayerCache.constFind(key);
    if (cached != m_importLayerCache.constEnd())
      return;
    RS_Layer *existing = m_graphic->findLayer(name);
    if (existing != nullptr) {
      m_importLayerCache.insert(key, existing);
      return;
    }
  }
  auto *layer = new RS_Layer(name);
  RS_DEBUG->print("RS_FilterDXF::addLayer: set pen");
  layer->setPen(attributesToPen(&data));

  RS_DEBUG->print("RS_FilterDXF::addLayer: flags");
  // AutoCAD turns a layer off with a negative colour, and keeps that apart from
  // frozen: either hides the layer, which remembers how it was saved
  const bool frozen = (data.flags & 0x01) != 0;
  const bool off = data.color < 0;
  if (frozen || off) {
    layer->freeze(true);
    layer->setHiddenAs(!off      ? RS_Layer::HiddenAs::Frozen
                       : frozen ? RS_Layer::HiddenAs::FrozenAndOff
                                : RS_Layer::HiddenAs::Off);
  }
  if (data.flags & 0x04) {
    layer->lock(true);
  }
  layer->setPrint(data.plotF);

  // parse extended data to read construction flag
  if (!data.extData.empty()) {
    if (!isIgnorableLayerExtData(data.extData)) {
      RS_DEBUG->print(RS_Debug::D_DEBUGGING,
                      "RS_FilterDXFRW::addLayer: layer %s has extended data",
                      layer->getName().toStdString().c_str());
    }
    if (classifyLayerConstructionMarker(data.extData) ==
        LayerConstructionMarkerStatus::Valid) {
      layer->setConstruction(true);
    }
  }
  // pre dxfrw 0.5.13 plot flag are used to store construction layer
  if (m_isLibDxfRw && m_libDxfRwVersion < LIBDXFRW_VERSION(0, 5, 13)) {
    layer->setConstruction(!data.plotF);
  }

  if (layer->isConstruction()) {
    RS_DEBUG->print(RS_Debug::D_WARNING,
                    "RS_FilterDXF::addLayer: layer %s is construction layer",
                    layer->getName().toStdString().c_str());
  }

  RS_DEBUG->print("RS_FilterDXF::addLayer: add layer to graphic");
  m_graphic->addLayer(layer);
  // RS_LayerList::add() deletes `layer` and updates the existing layer in
  // place instead when one with this name already exists (documented on
  // that function) - which happens for "0" on every import, since
  // RS_Graphic always bootstraps a default "0" layer before this runs.
  // Re-resolve rather than trusting `layer`, which may already be freed.
  layer = m_graphic->findLayer(name);
  m_graphic->dwgAdvancedMetadata().addLayerTableEntry(data);
  m_importLayerCache.insert(key, layer);
  RS_DEBUG->print("RS_FilterDXF::addLayer: OK");
}

void RS_FilterDXFRW::addLType(const DRW_LType &data) {
  if (m_graphic == nullptr || data.name.empty())
    return;
  m_graphic->dwgAdvancedMetadata().addLineTypeName(data);
  auto *entry = new LC_LineType(QString::fromUtf8(data.name.c_str()));
  entry->description = QString::fromUtf8(data.desc.c_str());
  entry->pattern = data.path;
  entry->hasImportedRecord = true;
  m_graphic->addLineType(entry);
}

void RS_FilterDXFRW::addTextStyle(const DRW_Textstyle &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addTextStyleName(data);
}

void RS_FilterDXFRW::addAppId(const DRW_AppId &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addAppIdTableEntry(data);
}

/**
 * Implementation of the method which handles dimension styles.
 */
void RS_FilterDXFRW::addDimStyle(const DRW_Dimstyle &data) {
  RS_DEBUG->print("RS_FilterDXFRW::addLayer");
  m_graphic->dwgAdvancedMetadata().addDimStyleTableEntry(data);
  QString dimStyleName = m_graphic->getVariableString("$DIMSTYLE", "standard");

  if (QString::compare(data.name.c_str(), dimStyleName, Qt::CaseInsensitive) ==
      0) {
    if (m_isLibDxfRw && m_libDxfRwVersion < LIBDXFRW_VERSION(0, 6, 2)) {
      m_graphic->addVariable(
          "$DIMDEC",
          m_graphic->getVariableInt("$DIMDEC",
                                    m_graphic->getVariableInt("$LUPREC", 4)),
          70);
      m_graphic->addVariable(
          "$DIMADEC",
          m_graphic->getVariableInt("$DIMADEC",
                                    m_graphic->getVariableInt("$AUPREC", 2)),
          70);
      // do nothing;
    } else {
      m_graphic->addVariable("$DIMDEC", data.dimdec, 70);
      m_graphic->addVariable("$DIMADEC", data.dimadec, 70);
    }
  }

  LC_DimStyle *dimStyle = createDimStyle(data);
  m_graphic->addDimStyle(dimStyle);
}

// todo - sand - ucs - rework to direct setup of LC_GraphicViewport instead of
// RS_GraphicView But this modification requires cleanup of the overall file
// open flow, so leave it as it is for now
/**
 * Implementation of the method which handles vports.
 */
void RS_FilterDXFRW::addVport(const DRW_Vport &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addVport(data);
  QString name = QString::fromStdString(data.name);
  if (name.toLower() == "*active") {
    data.grid == 1 ? m_graphic->setGridOn(true) : m_graphic->setGridOn(false);
    m_graphic->setIsometricGrid(data.snapStyle);
    m_graphic->setIsoView(static_cast<RS2::IsoGridViewType>(data.snapIsopair));
    const RS_GraphicView *gv =
        m_graphic->getGraphicView(); // fixme - sand - review this dependency
    if (gv != nullptr) {
      const double width = data.height * data.ratio;
      // todo - sand - ucs - investigate support/usage of different x and y
      // factors.
      double factorX = gv->getWidth() / width;
      const double factorY = gv->getHeight() / data.height;
      if (factorX > factorY) {
        factorX = factorY;
      }
      const int ox = gv->getWidth() - data.center.x * 2 * factorX;
      const int oy = gv->getHeight() - data.center.y * 2 * factorX;
      gv->getViewPort()->justSetOffsetAndFactor(ox, oy, factorX);
    }
  }
}

void RS_FilterDXFRW::addUCS(const DRW_UCS &data) {
  RS_DEBUG->print("RS_FilterDXF::addUCS");
  RS_DEBUG->print("  adding ucs: %s", data.name.c_str());
  RS_DEBUG->print("RS_FilterDXF::addUCS: creating ucs");

  const QString name = QString::fromUtf8(data.name.c_str());
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addUcs(data);
  if (!name.isEmpty() && m_graphic->findNamedUCS(name) != nullptr) {
    const int existingIndex = m_graphic->getUCSList()->getIndex(name);
    m_graphic->dwgAdvancedMetadata().mapUcsToDocumentItem(
        data.handle, data.name, existingIndex);
    return;
  }

  auto *ucs = new LC_UCS(name);
  const auto origin = RS_Vector(data.origin.x, data.origin.y, data.origin.z);
  ucs->setOrigin(origin);

  ucs->setElevation(data.elevation);
  ucs->setOrthoType(data.orthoType);

  const auto orthoOrigin =
      RS_Vector(data.orthoOrigin.x, data.orthoOrigin.y, data.orthoOrigin.z);
  ucs->setOrthoOrigin(orthoOrigin);

  const auto xAxis = RS_Vector(data.xAxisDirection.x, data.xAxisDirection.y,
                               data.xAxisDirection.z);
  ucs->setXAxis(xAxis);

  const auto yAxis = RS_Vector(data.yAxisDirection.x, data.yAxisDirection.y,
                               data.yAxisDirection.z);
  ucs->setYAxis(yAxis);

  RS_DEBUG->print("RS_FilterDXF::addUCS: add ucs to graphic");
  m_graphic->addUCS(ucs);
  const int documentItemIndex = m_graphic->getUCSList()->getIndex(name);
  m_graphic->dwgAdvancedMetadata().mapUcsToDocumentItem(data.handle, data.name,
                                                        documentItemIndex);
  RS_DEBUG->print("RS_FilterDXF::addUCS: OK");
}

void RS_FilterDXFRW::addView(const DRW_View &data) {
  RS_DEBUG->print("RS_FilterDXF::addView");
  RS_DEBUG->print("  adding view: %s", data.name.c_str());
  RS_DEBUG->print("RS_FilterDXF::addView: creating view");

  if (m_graphic != nullptr) {
    m_graphic->dwgAdvancedMetadata().addView(data);
  }
  QString name = QString::fromUtf8(data.name.c_str());
  if (!name.isEmpty() && m_graphic->findNamedView(name) != nullptr) {
    const int existingIndex = m_graphic->getViewList()->getIndex(name);
    m_graphic->dwgAdvancedMetadata().mapViewToDocumentItem(
        data.handle, data.name, existingIndex);
    return;
  }
  auto *view = new LC_View(name);
  const auto center = RS_Vector(data.center.x, data.center.y, data.center.z);
  view->setCenter(center);

  const auto size = RS_Vector(data.size.x, data.size.y, data.size.z);
  view->setSize(size);

  const auto targetPoint =
      RS_Vector(data.targetPoint.x, data.targetPoint.y, data.targetPoint.z);
  view->setTargetPoint(targetPoint);

  const auto viewDirection =
      RS_Vector(data.viewDirectionFromTarget.x, data.viewDirectionFromTarget.y,
                data.viewDirectionFromTarget.z);
  view->setViewDirection(viewDirection);

  view->setLensLen(data.lensLen);
  view->setCameraPlottable(data.cameraPlottable);

  view->setRenderMode(data.renderMode);
  view->setBackClippingPlaneOffset(data.backClippingPlaneOffset);
  view->setFrontClippingPlaneOffset(data.frontClippingPlaneOffset);
  view->setTwistAngle(data.twistAngle);
  view->setFlags(data.flags); // todo - review, use differ properties?
  view->setViewMode(
      data.viewMode); // todo - probably it might be simpler than long?

  if (data.hasUCS) {
    const auto ucs = new LC_UCS();

    const auto ucsOrigin =
        RS_Vector(data.ucsOrigin.x, data.ucsOrigin.y, data.ucsOrigin.z);
    const auto ucsXAxis =
        RS_Vector(data.ucsXAxis.x, data.ucsXAxis.y, data.ucsXAxis.z);
    const auto ucsYAxis =
        RS_Vector(data.ucsYAxis.x, data.ucsYAxis.y, data.ucsYAxis.z);
    ucs->setOrthoOrigin(RS_Vector(false));
    ucs->setOrigin(ucsOrigin);
    ucs->setXAxis(ucsXAxis);
    ucs->setYAxis(ucsYAxis);
    ucs->setElevation(data.ucsElevation);
    ucs->setOrthoType(data.ucsOrthoType);
    view->setUCS(ucs);
  }

  RS_DEBUG->print("RS_FilterDXF::addView: set pen");

  RS_DEBUG->print("RS_FilterDXF::addView: add view to graphic");
  m_graphic->addNamedView(view);
  const int documentItemIndex = m_graphic->getViewList()->getIndex(name);
  m_graphic->dwgAdvancedMetadata().mapViewToDocumentItem(data.handle, data.name,
                                                         documentItemIndex);
  RS_DEBUG->print("RS_FilterDXF::addView: OK");
}

void RS_FilterDXFRW::addVisualStyle(const DRW_VisualStyle &data) {
  if (m_graphic != nullptr)
    m_graphic->dwgAdvancedMetadata().addVisualStyle(data);
}

/**
 * Implementation of the method which handles blocks.
 *
 * @todo Adding blocks to blocks (stack for m_currentContainer)
 */
void RS_FilterDXFRW::addBlock(const DRW_Block &data) {
  RS_DEBUG->print("RS_FilterDXF::addBlock");
  RS_DEBUG->print("  adding block: %s", data.name.c_str());
  /*TODO correct handle of model-space*/

  const QString name = QString::fromUtf8(data.name.c_str());
  const QString mid = name.mid(1, 11);
  // Prevent special blocks (paper_space, model_space) from being added:
  if (mid.toLower() != "paper_space" && mid.toLower() != "model_space") {
    RS_Vector bp(data.basePoint.x, data.basePoint.y);
    RS_BlockData blockData(name, bp, false);
    blockData.previewData = data.previewData;
    auto block = new RS_Block(m_graphic, blockData);
    block->setInsertionUnits(data.insUnits);
    if (data.parentHandle != DRW::NoHandle)
      block->setSourceHandle(static_cast<quint32>(data.parentHandle));
    // block->setFlags(flags);

    if (m_graphic->addBlock(block)) {
      m_currentContainer = block;
      m_blockHash.insert(data.parentHandle, m_currentContainer);

      // Bound/unbound XREF: load the external file and embed its
      // modelspace contents into this block. Layers are namespaced
      // `<blockName>|<layerName>` per AutoCAD BIND convention.
      // Bit 0x04 = XREF, bit 0x08 = XREF overlay.
      const bool isXref = (data.flags & 0x0c) != 0;
      if (isXref) {
        m_xrefBlockNames.insert(name);
        if (!data.xrefPath.empty()) {
          embedXref(block, QString::fromUtf8(data.xrefPath.c_str()), name);
        }
      }
    } else {
      // RS_BlockList::add returns false on name collision and
      // deletes the block. Without updating m_currentContainer,
      // subsequent addEntity calls would leak into whatever the
      // previous endBlock left behind (typically m_graphic). Route
      // them to m_dummyContainer so the failure is contained.
      m_blockHash.insert(data.parentHandle, m_dummyContainer);
      m_currentContainer = m_dummyContainer;
    }
  } else {
    if (mid.toLower() == "model_space") {
      m_blockHash.insert(data.parentHandle, m_graphic);
    } else {
      m_blockHash.insert(data.parentHandle, m_dummyContainer);
    }
    // Layouts name these block records; a save must find them by name.
    m_graphic->dwgAdvancedMetadata().addSpaceBlockRecord(
        static_cast<std::uint32_t>(data.parentHandle), data.name);
  }
}

QString RS_FilterDXFRW::resolveXrefPath(const QString &xrefPath) const {
  if (xrefPath.isEmpty())
    return {};

  // Normalize separators: XREFs authored on Windows store backslashes
  // that QFileInfo doesn't recognize on Unix.
  QString normalized = xrefPath;
  normalized.replace('\\', '/');

  // 1. Try the stored path verbatim (could be absolute on this host).
  if (QFileInfo::exists(normalized))
    return QFileInfo(normalized).absoluteFilePath();

  QFileInfo host(m_file);
  const QString hostDir = host.absolutePath();

  // 2. Treat stored path as relative to host file's directory.
  {
    const QString f = hostDir + "/" + normalized;
    if (QFileInfo::exists(f))
      return QFileInfo(f).absoluteFilePath();
  }

  // 3. host-dir + basename (most common: XREF was authored on a
  //    different machine but file shipped alongside the host).
  const QString basename = QFileInfo(normalized).fileName();
  {
    const QString f = hostDir + "/" + basename;
    if (QFileInfo::exists(f))
      return QFileInfo(f).absoluteFilePath();
  }

  // 4-5. Tolerant match in host-dir: case-insensitive + space-to-underscore
  //      normalization on the stem; accept .dwg or .dxf extension.
  const QString basenameNorm = basename.toLower().replace(' ', '_');
  QFileInfo basenameInfo(basenameNorm);
  const QString stemNorm = basenameInfo.completeBaseName();
  QDir dir(hostDir);
  const QStringList entries =
      dir.entryList({QStringLiteral("*.dwg"), QStringLiteral("*.DWG"),
                     QStringLiteral("*.dxf"), QStringLiteral("*.DXF")},
                    QDir::Files);
  for (const QString &entry : entries) {
    const QString entryNorm = entry.toLower().replace(' ', '_');
    if (entryNorm == basenameNorm) {
      return dir.absoluteFilePath(entry);
    }
    QFileInfo entryInfo(entry);
    const QString entryStemNorm =
        entryInfo.completeBaseName().toLower().replace(' ', '_');
    if (entryStemNorm == stemNorm) {
      return dir.absoluteFilePath(entry);
    }
  }

  return {};
}

bool RS_FilterDXFRW::embedXref(RS_Block *block, const QString &xrefPath,
                               const QString &blockName) {
  if (!block)
    return false;
  RS_DEBUG->print("RS_FilterDXFRW::embedXref: %s -> %s", qPrintable(blockName),
                  qPrintable(xrefPath));

  const QString resolved = resolveXrefPath(xrefPath);
  if (resolved.isEmpty()) {
    if (m_xrefSnapshotProvider) {
      QByteArray ignored;
      m_xrefSnapshotProvider(QString{}, ignored);
    }
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("XREF not resolved for block \"%1\": %2 (file not found in "
                    "host directory). The block will render as empty.")
            .arg(blockName, xrefPath));
    return false;
  }

  if (m_xrefStack.count(resolved) > 0) {
    RS_DEBUG->print("  XREF cycle detected, skipping: %s",
                    qPrintable(resolved));
    return false;
  }
  if (m_xrefStack.size() >= 8) {
    RS_DEBUG->print("  XREF depth limit reached at %s", qPrintable(resolved));
    return false;
  }
  m_xrefStack.insert(resolved);

  RS_Graphic ext;
  RS_FilterDXFRW xrefFilter;
  xrefFilter.m_deferOffsetAdmission = m_deferOffsetAdmission;
  xrefFilter.m_offsetCurveCacheOnlyImport = m_offsetCurveCacheOnlyImport;
  xrefFilter.m_offsetImportBudget = m_offsetImportBudget;
  xrefFilter.m_xrefSnapshotProvider = m_xrefSnapshotProvider;
  xrefFilter.m_directImportContext = m_directImportContext;
#ifdef DWGSUPPORT
  xrefFilter.m_testBeforeDwgOpen = m_testBeforeDwgOpen;
#endif
  xrefFilter.m_xrefStack = m_xrefStack; // propagate cycle guard
  const bool isDwg =
      resolved.endsWith(QStringLiteral(".dwg"), Qt::CaseInsensitive);
  const RS2::FormatType fmt = isDwg ? RS2::FormatDWG : RS2::FormatDXFRW;
  QByteArray xrefSnapshot;
  const bool ok = m_xrefSnapshotProvider
      ? m_xrefSnapshotProvider(resolved, xrefSnapshot) &&
            xrefFilter.fileImportBytes(ext, resolved, fmt, xrefSnapshot)
      : xrefFilter.fileImport(ext, resolved, fmt);

  m_xrefStack.erase(resolved);

  if (!ok) {
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("XREF load failed for block \"%1\": %2")
            .arg(blockName, resolved));
    return false;
  }

  // Layer namespacing: copy the XREF's layers into the host with prefix.
  RS_LayerList *extLayers = ext.getLayerList();
  RS_LayerList *hostLayers = m_graphic ? m_graphic->getLayerList() : nullptr;
  if (extLayers && hostLayers) {
    for (unsigned i = 0; i < extLayers->count(); ++i) {
      RS_Layer *extLyr = extLayers->at(i);
      if (!extLyr)
        continue;
      const QString nsName = blockName + "|" + extLyr->getName();
      if (!hostLayers->find(nsName)) {
        RS_Layer *clone = extLyr->clone();
        clone->setName(nsName);
        hostLayers->add(clone);
      }
    }
  }

  // Keep the host definition even for a solid line type (zero dashes).
  // The paste merge would fill that pattern from the XREF and change
  // existing host geometry. Only copy definitions for missing names.
  if (m_graphic) {
    for (unsigned i = 0; i < ext.countLineTypes(); ++i) {
      const auto *entry = ext.lineTypeAt(i);
      if (entry->origin == LC_LineType::Origin::BuiltIn ||
          m_graphic->findLineType(entry->name))
        continue;
      auto *copy = new LC_LineType(entry->name);
      copy->description = entry->description;
      copy->pattern = entry->pattern;
      m_graphic->addLineType(copy);
    }
  }

  // Points @p entity and its children at the host's namespaced copies of
  // the XREF's layers. This reads the raw layer pointer: once an entity is
  // parented into the host, getLayer() only answers layers of the host's
  // own list, so it would report none for the XREF's layers and leave them
  // in place. No pointer to an XREF layer may survive: they are freed with
  // `ext` when this function returns.
  std::function<void(RS_Entity *)> redirectLayers = [&](RS_Entity *entity) {
    RS_Layer *extLyr = entity->getLayer(false);
    if (extLyr != nullptr) {
      RS_Layer *hostLyr = nullptr;
      if (hostLayers && extLayers && extLayers->contains(extLyr)) {
        hostLyr = hostLayers->find(blockName + "|" + extLyr->getName());
      }
      entity->setLayer(hostLyr);
    }
    if (entity->isContainer() &&
        static_cast<RS_EntityContainer *>(entity)->isOwner()) {
      for (RS_Entity *child : *static_cast<RS_EntityContainer *>(entity)) {
        if (child != nullptr)
          redirectLayers(child);
      }
    }
  };

  // Per-entity clone helper: clone @p src, redirect its layer pointers to
  // the host's namespaced layers, and (if it's an INSERT) rewrite its block
  // name reference to the namespaced form. Returns the cloned entity
  // owned by no parent yet; caller adds it to the target container.
  auto cloneAndRedirect = [&](const RS_Entity *src,
                              RS_EntityContainer *target) -> RS_Entity * {
    if (!src)
      return nullptr;
    RS_Entity *cloned = src->clone();
    if (!cloned)
      return nullptr;
    cloned->setParent(target);
    redirectLayers(cloned);
    if (cloned->rtti() == RS2::EntityInsert) {
      auto *ins = static_cast<RS_Insert *>(cloned);
      const QString ref = ins->getName();
      // Don't rewrite if the reference is already namespaced (defensive
      // — shouldn't happen for a freshly-loaded XREF source, but harmless).
      if (!ref.startsWith(blockName + "|")) {
        ins->setName(blockName + "|" + ref);
      }
    }
    return cloned;
  };

  // Block-def propagation: clone every block definition from the XREF
  // source into the host's blockList with namespaced name. Without this,
  // any cloned RS_Insert (whether at modelspace top-level or inside a
  // cloned block def) would reference a block name that doesn't exist
  // in the host, leaving a dangling reference.
  RS_BlockList *extBlocks = ext.getBlockList();
  RS_BlockList *hostBlocks = m_graphic ? m_graphic->getBlockList() : nullptr;
  int blockDefsCopied = 0;
  if (extBlocks && hostBlocks) {
    for (int i = 0; i < extBlocks->count(); ++i) {
      RS_Block *extBk = extBlocks->at(i);
      if (!extBk)
        continue;
      const QString origName = extBk->getName();
      // Skip special blocks — *MODEL_SPACE/*PAPER_SPACE aren't in
      // blockList anyway, but be defensive.
      if (origName.startsWith(QLatin1String("*Model_Space"),
                              Qt::CaseInsensitive) ||
          origName.startsWith(QLatin1String("*Paper_Space"),
                              Qt::CaseInsensitive)) {
        continue;
      }
      const QString nsName = blockName + "|" + origName;
      if (hostBlocks->find(nsName))
        continue; // already present

      auto nsBlock = std::make_unique<RS_Block>(
          m_graphic, RS_BlockData(nsName, extBk->getBasePoint(), false));
      for (auto *e : *extBk) {
        if (auto *cloned = cloneAndRedirect(e, nsBlock.get())) {
          nsBlock->addEntity(cloned);
        }
      }
      // RS_BlockList::add takes ownership on success and deletes on failure,
      // so either way the raw pointer is consumed once released here.
      if (!hostBlocks->add(nsBlock.release())) {
        // Name collision against an existing host block — already deleted.
      } else {
        ++blockDefsCopied;
      }
    }
  }

  // Move modelspace entities (top-level) into the local block, with
  // their layer pointers + INSERT block-name references redirected.
  int moved = 0;
  QList<RS_Entity *> snapshot;
  for (auto *e : ext)
    snapshot.push_back(e);
  for (RS_Entity *e : snapshot) {
    if (auto *cloned = cloneAndRedirect(e, block)) {
      block->addEntity(cloned);
      ++moved;
    }
  }

  RS_DEBUG->print("  XREF embedded: %d entities + %d block defs into "
                  "block \"%s\"",
                  moved, blockDefsCopied, qPrintable(blockName));
  return true;
}

void RS_FilterDXFRW::setBlock(const int handle) {
  if (m_blockHash.contains(handle)) {
    m_currentContainer = m_blockHash.value(handle);
  } else {
    m_currentContainer = m_graphic;
  }
  // Never leave a null container: subsequent addEntity would SIGSEGV.
  // Fall back to the import sink used for paper-space / name collisions.
  if (m_currentContainer == nullptr) {
    m_currentContainer =
        m_dummyContainer != nullptr ? m_dummyContainer : m_graphic;
  }
}

/**
 * Implementation of the method which closes blocks.
 */
void RS_FilterDXFRW::endBlock() {
  if (m_currentContainer != nullptr &&
      m_currentContainer->rtti() == RS2::EntityBlock) {
    auto bk = static_cast<RS_Block *>(m_currentContainer);
    // remove unnamed blocks *D only if version != R12
    if (m_version != 1009 && m_graphic != nullptr) {
      if (bk->getName().startsWith("*D")) {
        m_graphic->removeBlock(bk);
      }
    }
  }
  m_currentContainer = m_graphic;
}

#ifdef DWGSUPPORT
LC_DimStyle *RS_FilterDXFRW::createDimStyle(const DRW_Dimstyle &s) {
  auto *result = new LC_DimStyle();
  QString name = QString::fromUtf8(s.name.c_str());
  result->setName(name);

  bool styleForEntityType = !result->isBaseStyle();
  if (styleForEntityType) {
    result->setModifyCheckMode(LC_DimStyle::ModificationAware::ALL);
  }

  auto arrowStyle = result->arrowhead();

  // A block name may come from the legacy plain-name group (5/6/7, always
  // present pre-V2000) or from a V2000+ handle to the BLOCK_RECORD (342-344).
  // Some writers emit both (the handle is a mirror); others (DIMLDRBLK's 341
  // always, and some V2000+ writers for 342-344 too) emit only the handle.
  // Resolving a handle needs the BLOCK_RECORD table, which the DIMSTYLE table
  // can precede in the file, so it is deferred: apply the immediate name (if
  // any) now, and queue the handle to be resolved once the whole file, and
  // so every table, has been read (see resolvePendingDimStyleArrowBlocks()).
  const auto arrowBlockName = [this](const DRW_Dimstyle &style, const char *key,
                                     const dwgHandle &handle,
                                     std::function<void(const QString &)> apply) {
    const DRW_Variant *v = checkedDimStyleVariable(style, key);
    if (v != nullptr) {
      apply(strVal(v));
    }
    if (handle.ref != 0) {
      m_pendingDimStyleArrowRefs.push_back({handle.ref, std::move(apply)});
    }
  };

  arrowBlockName(s, "$DIMBLK", s.dimblkH, [arrowStyle](const QString &n) {
    arrowStyle->setSameBlockName(n);
  });
  arrowBlockName(s, "$DIMBLK1", s.dimblk1H, [arrowStyle](const QString &n) {
    arrowStyle->setArrowHeadBlockNameFirst(n);
  });
  arrowBlockName(s, "$DIMBLK2", s.dimblk2H, [arrowStyle](const QString &n) {
    arrowStyle->setArrowHeadBlockNameSecond(n);
  });
  DRW_Variant *var = checkedDimStyleVariable(s, "$DIMASZ");
  if (var != nullptr) {
    arrowStyle->setSize(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTSZ");
  if (var != nullptr) {
    arrowStyle->setTickSize(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMSAH");
  if (var != nullptr) {
    arrowStyle->setUseSeparateArrowHeads(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMSOXD");
  if (var != nullptr) {
    arrowStyle->setSuppressionsRaw(var->i_val());
  }

  auto scaleStyle = result->scaling();
  var = checkedDimStyleVariable(s, "$DIMSCALE");
  if (var != nullptr) {
    scaleStyle->setScale(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMLFAC");
  if (var != nullptr) {
    scaleStyle->setLinearFactor(var->d_val());
  }

  // A variable holds the linetype name; the record holds its LTYPE handle.
  // No reference means ByBlock, also in a style for one dimension type.
  const auto lineTypeName = [&](const char *key, const dwgHandle &handle) {
    const DRW_Variant *v = checkedDimStyleVariable(s, key);
    const QString name = v != nullptr
                             ? strVal(v)
                             : lineTypeNameForHandle(m_graphic, handle.ref);
    return name.isEmpty() ? QStringLiteral("ByBlock") : name;
  };

  auto extLineStyle = result->extensionLine();

  var = checkedDimStyleVariable(s, "$DIMEXO");
  if (var != nullptr) {
    extLineStyle->setDistanceFromOriginPoint(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMEXE");
  if (var != nullptr) {
    extLineStyle->setDistanceBeyondDimLine(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMFXL");
  if (var != nullptr) {
    extLineStyle->setFixedLength(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMFXLON");
  if (var != nullptr) {
    extLineStyle->setHasFixedLength(var->i_val() == 1);
  }
  var = checkedDimStyleVariable(s, "$DIMLWE");
  if (var != nullptr) {
    extLineStyle->setLineWidthRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMCLRE");
  if (var != nullptr) {
    extLineStyle->setColor(LC_ColorNumbers::numberToColor(var->i_val()));
  }
  var = checkedDimStyleVariable(s, "$DIMSE1");
  if (var != nullptr) {
    extLineStyle->setSuppressFirstRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMSE2");
  if (var != nullptr) {
    extLineStyle->setSuppressSecondRaw(var->i_val());
  }
  extLineStyle->setLineTypeFirst(lineTypeName("$DIMLTEX1", s.dimltex1H));
  extLineStyle->setLineTypeSecond(lineTypeName("$DIMLTEX2", s.dimltex2H));

  auto dimLineStyle = result->dimensionLine();
  var = checkedDimStyleVariable(s, "$DIMLWD");
  if (var != nullptr) {
    dimLineStyle->setLineWidthRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMDLE");
  if (var != nullptr) {
    dimLineStyle->setDistanceBeyondExtLinesForObliqueStroke(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMDLI");
  if (var != nullptr) {
    dimLineStyle->setBaselineDimLinesSpacing(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMGAP");
  if (var != nullptr) {
    dimLineStyle->setLineGap(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMCLRD");
  if (var != nullptr) {
    dimLineStyle->setColor(LC_ColorNumbers::numberToColor(var->i_val()));
  }
  var = checkedDimStyleVariable(s, "$DIMSD1");
  if (var != nullptr) {
    dimLineStyle->setSuppressFirstLineRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMSD2");
  if (var != nullptr) {
    dimLineStyle->setSuppressSecondLineRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTOFL");
  if (var != nullptr) {
    dimLineStyle->setDrawPolicyForOutsideTextRaw(var->i_val());
  }
  dimLineStyle->setLineType(lineTypeName("$DIMLTYPE", s.dimltypeH));

  auto textStyle = result->text();
  var = checkedDimStyleVariable(s, "$DIMTXT");
  if (var != nullptr) {
    textStyle->setHeight(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTXSTY");
  if (var != nullptr) {
    auto dimtxsty = strVal(var);
    prepareTextStyleName(dimtxsty);
    textStyle->setStyle(dimtxsty); // fixme - resolve via table?
  }
  var = checkedDimStyleVariable(s, "$DIMTOH");
  if (var != nullptr) {
    textStyle->setOrientationOutsideRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTIH");
  if (var != nullptr) {
    textStyle->setOrientationInsideRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMJUST");
  if (var != nullptr) {
    textStyle->setHorizontalPositioningRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMCLRT");
  if (var != nullptr) {
    textStyle->setColor(LC_ColorNumbers::numberToColor(var->i_val()));
  }
  var = checkedDimStyleVariable(s, "$DIMTAD");
  if (var != nullptr) {
    textStyle->setVerticalPositioningRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTIX");
  if (var != nullptr) {
    textStyle->setExtLinesRelativePlacementRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTFILL");
  if (var != nullptr) {
    textStyle->setBackgroundFillModeRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTFILLCLR");
  if (var != nullptr) {
    textStyle->setExplicitBackgroundFillColor(LC_ColorNumbers::numberToColor(var->i_val()));
  }
  var = checkedDimStyleVariable(s, "$DIMTXTDIRECTION");
  if (var != nullptr) {
    textStyle->setReadingDirectionRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTVP");
  if (var != nullptr) {
    textStyle->setVerticalDistanceToDimLine(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMUPT");
  if (var != nullptr) {
    textStyle->setCursorControlPolicyRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTMOVE");
  if (var != nullptr) {
    textStyle->setPositionMovementPolicyRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMATFIT");
  if (var != nullptr) {
    textStyle->setUnsufficientSpacePolicyRaw(var->i_val());
  }

  auto zerosSuppression = result->zerosSuppression();

  var = checkedDimStyleVariable(s, "$DIMZIN");
  if (var != nullptr) {
    zerosSuppression->setLinearRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMAZIN");
  if (var != nullptr) {
    zerosSuppression->setAngularRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTZIN");
  if (var != nullptr) {
    zerosSuppression->setToleranceRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMALTZ");
  if (var != nullptr) {
    zerosSuppression->setAltLinearRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMALTTZ");
  if (var != nullptr) {
    zerosSuppression->setAltToleranceRaw(var->i_val());
  }

  auto linearFormat = result->linearFormat();

  var = checkedDimStyleVariable(s, "$DIMLUNIT");
  if (var != nullptr) {
    linearFormat->setFormatRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMDSEP");
  if (var != nullptr) {
    linearFormat->setDecimalFormatSeparatorChar(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMDEC");
  if (var != nullptr) {
    linearFormat->setDecimalPlaces(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMPOST");
  if (var != nullptr) {
    linearFormat->setPrefixOrSuffix(strVal(var));
  }
  var = checkedDimStyleVariable(s, "$DIMALT");
  if (var != nullptr) {
    linearFormat->setAlternateUnitsRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMALTU");
  if (var != nullptr) {
    linearFormat->setAltFormatRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMALTD");
  if (var != nullptr) {
    linearFormat->setAltDecimalPlaces(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMALTF");
  if (var != nullptr) {
    linearFormat->setAltUnitsMultiplier(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMAPOST");
  if (var != nullptr) {
    linearFormat->setAltPrefixOrSuffix(strVal(var));
  }

  auto angularFormat = result->angularFormat();
  var = checkedDimStyleVariable(s, "$DIMAUNIT");
  if (var != nullptr) {
    angularFormat->setFormatRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMADEC");
  if (var != nullptr) {
    angularFormat->setDecimalPlaces(var->i_val());
  }

  auto linearRoundOff = result->roundOff();
  var = checkedDimStyleVariable(s, "$DIMRND");
  if (var != nullptr) {
    linearRoundOff->setRoundToValue(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMALTRND");
  if (var != nullptr) {
    linearRoundOff->setAltRoundToValue(var->d_val());
  }

  auto fractionStyle = result->fractions();
  var = checkedDimStyleVariable(s, "$DIMFRAC");
  if (var != nullptr) {
    fractionStyle->setStyleRaw(var->i_val());
  }

  auto radialStyle = result->radial();
  var = checkedDimStyleVariable(s, "$DIMCEN");
  if (var != nullptr) {
    radialStyle->setCenterMarkOrLineSize(var->d_val());
  }

  auto toleranceStyle = result->latteralTolerance();

  var = checkedDimStyleVariable(s, "$DIMTDEC");
  if (var != nullptr) {
    toleranceStyle->setDecimalPlaces(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMALTTD");
  if (var != nullptr) {
    toleranceStyle->setDecimalPlacesAltDim(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTOL");
  if (var != nullptr) {
    toleranceStyle->setAppendTolerancesToDimText(
        var->i_val()); // fixme - review
  }
  var = checkedDimStyleVariable(s, "$DIMTOLJ");
  if (var != nullptr) {
    toleranceStyle->setVerticalJustificationRaw(var->i_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTM");
  if (var != nullptr) {
    toleranceStyle->setLowerToleranceLimit(var->d_val()); // fixme - review
  }
  var = checkedDimStyleVariable(s, "$DIMTP");
  if (var != nullptr) {
    toleranceStyle->setUpperToleranceLimit(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMTFAC");
  if (var != nullptr) {
    toleranceStyle->setHeightScaleFactorToDimText(var->d_val());
  }
  var = checkedDimStyleVariable(s, "$DIMLIM");
  if (var != nullptr) {
    toleranceStyle->setLimitsAreGeneratedAsDefaultText(
        var->i_val()); // fixme - review
  }

  auto leaderStyle = result->leader();
  arrowBlockName(s, "$DIMLDRBLK", s.dimldrblkH, [leaderStyle](const QString &n) {
    leaderStyle->setArrowBlockName(n);
  });

  auto arc = result->arc();
  var = checkedDimStyleVariable(s, "$DIMARCSYM");
  if (var != nullptr) {
    arc->setArcSymbolPositionRaw(var->i_val());
  }

  // fixme - remove to MLeaderStyle
  /*auto mleaderStyle = result->mleader();
  var = s.get("$MLEADERSCALE");
  if (var != nullptr) {
      mleaderStyle->setScale(var->d_val());
  }*/
  // mleaderStyle->setScale(s.mleaderscale);

  parseDimStyleExtData(s, result);

  if (styleForEntityType) {
    result->setModifyCheckMode(LC_DimStyle::ModificationAware::SET);
  }
  return result;
}

bool RS_FilterDXFRW::resolveBlockNameByHandle(std::uint32_t blockHandle,
                                              QString &blockName) const {
  // The reading context lives on the DXF reader; it is null on the DWG read
  // path (and after the reader is torn down).  Resolution by handle is a
  // DXF-only facility — bail out safely otherwise.
  if (m_dxfR == nullptr)
    return false;
  std::string name =
      m_dxfR->getReadingContext()->resolveBlockRecordName(blockHandle);
  if (name.empty()) {
    return false;
  }
  blockName = name.c_str();
  return true;
}

// createDimStyle() queues one entry per DIMSTYLE arrow-block handle it can't
// resolve immediately (BLOCK_RECORD, read after DIMSTYLE within TABLES, isn't
// available yet). Called once the whole file has been read, while m_dxfR (and
// so its reading context) is still alive.
void RS_FilterDXFRW::resolvePendingDimStyleArrowBlocks() {
  for (const auto &pending : m_pendingDimStyleArrowRefs) {
    QString blockName;
    if (resolveBlockNameByHandle(pending.handle, blockName)) {
      pending.apply(blockName);
    }
  }
  m_pendingDimStyleArrowRefs.clear();
}

void RS_FilterDXFRW::parseDimStyleExtData(const DRW_Dimstyle &s,
                                          LC_DimStyle *result) {
  std::vector<DRW_Variant> tagData;
  int currentValType = 0;
  QString applicationName = "";
  bool expectType = false;
  // https://help.autodesk.com/view/OARX/2024/ENU/?guid=GUID-3F0380A5-1C15-464D-BC66-2C5F094BCFB9
  // https://documentation.help/AutoCAD-DXF/WS1a9193826455f5ff18cb41610ec0a2e719-7943.htm
  for (const auto &v : s.extData) {
    if (v == nullptr)
      continue;
    const int code = v->code();
    switch (code) {
    case 1001: {
      // application name
      if (!applicationName.isEmpty()) {
        applyParsedDimStyleExtData(result, applicationName, tagData);
        tagData.clear();
      }
      std::string value;
      if (readXDataString(v, 1001, value) != XDataReadResult::Valid) {
        applicationName.clear();
        tagData.clear();
        expectType = false;
        continue;
      }
      applicationName = QString::fromStdString(value);
      // Each section is "1001 appname" then one or more (1070 field-code,
      // value) pairs -- a 392/0 DIMTALN payload, say, or this PR's own
      // 380/<handle>. A fresh 1001 starts by expecting the first pair's
      // field code.
      expectType = true;
      continue;
    }
    case 1002: {
      // control name
      continue;
    }
    case 1070: // integer
    case 1071: {
      // long
      std::int64_t integerValue = 0;
      if (readXDataInteger(v, code, integerValue) != XDataReadResult::Valid ||
          !fitsXDataInt32(integerValue)) {
        continue;
      }
      const int val = static_cast<int>(integerValue);
      if (expectType) {
        // code of var
        currentValType = val;
        expectType = false;
      } else {
        // it fields
        auto intVar = DRW_Variant(currentValType, val);
        tagData.push_back(intVar);
        expectType = true;
      }
      break;
    }
    case 1040: // real
    case 1041: // distance
    case 1042: {
      // scale factor
      double value = 0.0;
      if (readXDataDouble(v, code, value) != XDataReadResult::Valid)
        continue;
      auto doubleVar = DRW_Variant(currentValType, value);
      tagData.push_back(doubleVar);
      expectType = true;
      break;
    }
    case 1005: {
      // A handle-typed value: ACAD_DSTYLE_DIM_LINETYPE and its _EXT1_/_EXT2_
      // siblings pair their 1070 type code with a 1005 handle here, not
      // another 1070/1040 value.
      std::string handle;
      if (readXDataString(v, 1005, handle) != XDataReadResult::Valid)
        continue;
      auto handleVar = DRW_Variant(currentValType, handle);
      tagData.push_back(handleVar);
      expectType = true;
      break;
    }
    default:
      continue;
    }
  }
  if (!applicationName.isEmpty()) {
    // process last app name setion
    applyParsedDimStyleExtData(result, applicationName, tagData);
    tagData.clear();
  }
}

void RS_FilterDXFRW::applyParsedDimStyleExtData(
    const LC_DimStyle *dimStyle, const QString &appName,
    const std::vector<DRW_Variant> &vector) {
  if (vector.empty()) {
    return;
  }
  const DRW_Variant *var = &vector.at(0);
  int code = var->code();
  // ACAD_DSTYLE_DIM_LINETYPE and its _EXT1_/_EXT2_ siblings hold the hex
  // handle of an LTYPE record, the same reference group 345-347 hold on
  // R2007+ (parseDimStyleGroups, "$DIMLTYPE").
  const auto dimStyleXDataLineTypeName = [this](const DRW_Variant *v) {
    bool ok = false;
    const std::uint32_t handle =
        QString::fromStdString(v->c_str()).toUInt(&ok, 16);
    return ok ? lineTypeNameForHandle(m_graphic, handle) : QString{};
  };

  if (appName == "ACAD_DSTYLE_DIMJAG") {
    if (code == 388) {
      // double val = var->d_val();
      // fixme - decide where to store it. this is "Jog Height Factor"
      // dimStyle->dimensionLine()->set
    }

    // code 388, float
  } else if (appName == "ACAD_DSTYLE_DIMTALN") {
    // code 392, int
    if (code == 392) {
      int val = var->i_val();
      dimStyle->latteralTolerance()->setAdjustmentRaw(val);
    }
  } else if (appName == "ACAD_DSTYLE_DIMBREAK") {
    // code 391, float
    if (code == 391) {
      // double val = var->d_val();
      // fixme - decide where to store it. This is "Dimension Break" in acad.
    }
  } else if (appName == "ACAD_DSTYLE_DIM_LINETYPE") {
    // code 380, handle: R2000/R2004 keep a style's own DIMLTYPE here instead
    // of in the group 345 that #2928 reads on R2007+ (dimStyleGroup's own
    // struct has no field for it at those versions).
    if (code == 380 && var->type() == DRW_Variant::STRING) {
      const QString name = dimStyleXDataLineTypeName(var);
      if (!name.isEmpty())
        dimStyle->dimensionLine()->setLineType(name);
    }
  } else if (appName == "ACAD_DSTYLE_DIM_EXT1_LINETYPE") {
    // code 381, handle: the R2000/R2004 form of group 346.
    if (code == 381 && var->type() == DRW_Variant::STRING) {
      const QString name = dimStyleXDataLineTypeName(var);
      if (!name.isEmpty())
        dimStyle->extensionLine()->setLineTypeFirst(name);
    }
  } else if (appName == "ACAD_DSTYLE_DIM_EXT2_LINETYPE") {
    // code 382, handle: the R2000/R2004 form of group 347.
    if (code == 382 && var->type() == DRW_Variant::STRING) {
      const QString name = dimStyleXDataLineTypeName(var);
      if (!name.isEmpty())
        dimStyle->extensionLine()->setLineTypeSecond(name);
    }
  }
}
#endif
