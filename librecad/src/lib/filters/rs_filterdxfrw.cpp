/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2015 A. Stebich (librecad@mail.lordofbikes.de)
** Copyright (C) 2011 Rallaz, rallazz@gmail.com
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2026 LibreCAD (librecad.org)
**
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License as published by the Free Software
** Foundation either version 2 of the License, or (at your option)
**  any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301
* USA
**
**********************************************************************/

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <sstream>
#include <streambuf>
#include <stack>
#include <type_traits>
#include <utility>
#include <vector>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryFile>
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
#include <QByteArrayView>
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QStringConverter>
#endif
#include <QStringList>

#include "drw_acis.h"
#include "dwg_fixed_handles.h"
#include "dxf_format.h"
#include "intern/dwgbufferw.h"
#include "intern/dwgsafety.h"
#include "intern/drw_textcodec.h"
#include "lc_offsetcurve.h"
#include "lc_offsetcurvecarrier.h"
#include "lc_offsetimportsession.h"
#include "../offset_worker/lc_offsetworkertolerance.h"
#include "lc_colornumbers.h"
#include "lc_containertraverser.h"
#include "lc_defaults.h"
#include "lc_dimarc.h"
#include "lc_dimarrowblock.h"
#include "lc_dimarrowregistry.h"
#include "lc_dimordinate.h"
#include "lc_dimstyle.h"
#include "lc_dwgadvancedmetadata.h"
#include "lc_extentitydata.h"
#include "lc_hyperbola.h"
#include "lc_hyperbolaspline.h"
#include "lc_linetype.h"
#include "lc_linetypenames.h"
#include "lc_mleader.h"
#include "lc_parabola.h"
#include "lc_parabolaspline.h"
#include "lc_splinehelper.h"
#include "lc_splinepoints.h"
#include "lc_shxshapenames.h"
#include "lc_tolerance.h"
#include "lc_wipeout.h"
#include "rs_arc.h"
#include "rs_block.h"
#include "rs_blocklist.h"
#include "rs_circle.h"
#include "lc_hatchdefinitionlines.h"
#include "lc_hatchdensity.h"
#include "lc_hatchdensitytext.h"
#include "rs_dialogfactory.h"
#include "rs_dialogfactoryinterface.h"
#include "rs_dimaligned.h"
#include "rs_dimangular.h"
#include "rs_dimdiametric.h"
#include "rs_dimlinear.h"
#include "rs_dimradial.h"
#include "rs_ellipse.h"
#include "rs_filterdxfrw.h"
#include "lc_filterdxfrwdetail.h"
#include "rs_graphicview.h"
#include "rs_hatch.h"
#include "rs_image.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_leader.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_mtext.h"
#include "rs_point.h"
#include "rs_polyline.h"
#include "rs_solid.h"
#include "rs_spline.h"
#include "rs_system.h"
#include "rs_text.h"

#ifdef DWGSUPPORT
#include "lc_graphicviewport.h"
#include "lc_ucs.h"
#include "lc_view.h"
#include "libdwgr.h"
#include "intern/dwgreader.h"
#include "rs_debug.h"
#endif // DWGSUPPORT

// Catch distribution builds against a libdxfrw before 0.6.4, where DRW_Hatch
// stored DXF group 52 raw instead of radians. Without this guard every legacy
// angle would be multiplied by 57.3 (see issue #1585).
#if !defined(DRW_HATCH_ANGLE_RADIANS) || DRW_HATCH_ANGLE_RADIANS != 1
#error "libdxfrw stores DXF hatch angles raw; LibreCAD needs DRW_HATCH_ANGLE_RADIANS 1 (libdxfrw 0.6.4)"
#endif

using namespace LC_FilterDxfrwDetail;

/**
 * Default constructor.
 *
 */
RS_FilterDXFRW::RS_FilterDXFRW() : RS_FilterInterface(), DRW_Interface() {
  RS_DEBUG->print("RS_FilterDXFRW::RS_FilterDXFRW()");

  m_currentContainer = nullptr;
  m_graphic = nullptr;
  // Init hash to change the QCAD "normal" style to the more correct ISO-3059
  // or draftsight symbol (AR*.shx) to sy*.lff
  m_fontList["arastro"] = "syastro";
  m_fontList["armap"] = "symap";
  m_fontList["armeteo"] = "symeteo";
  m_fontList["armusic"] = "symusic";
  m_fontList["math"] = "symath";
  m_fontList["normal"] = "iso";
  m_fontList["normallatin1"] = "iso";
  m_fontList["normallatin2"] = "iso";

  RS_DEBUG->print("RS_FilterDXFRW::RS_FilterDXFRW(): OK");
}

/**
 * Destructor.
 */
RS_FilterDXFRW::~RS_FilterDXFRW() {
  RS_DEBUG->print("RS_FilterDXFRW::~RS_FilterDXFRW(): OK");
}

// fixme - sand - non informative error message (mixed file format which is
// known)
QString RS_FilterDXFRW::lastError() const {
  if (m_sourceChangedDuringRead)
    return QObject::tr("The source file changed while it was being read.",
                       "RS_FilterDXFRW");
  switch (m_errorCode) {
  case DRW::BAD_NONE:
    return (QObject::tr("no DXF/DWG error", "RS_FilterDXFRW"));
  case DRW::BAD_OPEN:
    return (QObject::tr("error opening DXF/DWG file", "RS_FilterDXFRW"));
  case DRW::BAD_VERSION:
    if (m_dwgVersion != DRW::UNKNOWNV) {
      return QObject::tr(
                 "Cannot open DWG: file is %1; LibreCAD supports %2 and newer. "
                 "Convert with GNU LibreDWG (dwgread / dwg2dxf) or re-save "
                 "from a recent CAD tool.",
                 "RS_FilterDXFRW")
          .arg(dwgVersionDisplay(m_dwgVersion))
          .arg(dwgVersionDisplay(DRW::AC1012));
    }
    return (QObject::tr("unsupported DXF/DWG file version", "RS_FilterDXFRW"));
  case DRW::BAD_READ_METADATA:
    return (QObject::tr("error reading DXF/DWG meta data", "RS_FilterDXFRW"));
  case DRW::BAD_READ_FILE_HEADER:
    return (QObject::tr("error reading DXF/DWG file header", "RS_FilterDXFRW"));
  case DRW::BAD_READ_HEADER:
    return (QObject::tr("error reading DXF/DWG header data", "RS_FilterDXFRW"));
  case DRW::BAD_READ_HANDLES:
    return (QObject::tr("error reading DXF/DWG object map", "RS_FilterDXFRW"));
  case DRW::BAD_READ_CLASSES:
    return (QObject::tr("error reading DXF/DWG classes", "RS_FilterDXFRW"));
  case DRW::BAD_READ_TABLES:
    return (QObject::tr("error reading DXF/DWG tables", "RS_FilterDXFRW"));
  case DRW::BAD_READ_BLOCKS:
    return (QObject::tr("error reading DXF/DWG blocks", "RS_FilterDXFRW"));
  case DRW::BAD_READ_ENTITIES:
    return (QObject::tr("error reading DXF/DWG entities", "RS_FilterDXFRW"));
  case DRW::BAD_READ_OBJECTS:
    return (QObject::tr("error reading DXF/DWG objects", "RS_FilterDXFRW"));
  case DRW::BAD_READ_SECTION:
    return (QObject::tr("error reading DXF/DWG sections", "RS_FilterDXFRW"));
  case DRW::BAD_CODE_PARSED:
    return (QObject::tr("error reading DXF/DWG code", "RS_FilterDXFRW"));
  default:
    break;
  }

  return RS_FilterInterface::lastError();
}

namespace {

#ifdef DWGSUPPORT
int versionIdForDwg(DRW::Version version) noexcept {
  switch (version) {
  case DRW::AC1009: return 1009;
  case DRW::AC1012: return 1012;
  case DRW::AC1014: return 1014;
  case DRW::AC1015: return 1015;
  case DRW::AC1018: return 1018;
  case DRW::AC1021: return 1021;
  case DRW::AC1024: return 1024;
  case DRW::AC1027: return 1027;
  case DRW::AC1032: return 1032;
  default: return 0;
  }
}
#endif

// Expand NoUpdate INSERTs even after a failed read, which the caller may keep.
void updateImportedInserts(RS_Graphic &graphic) {
  // BLOCK_CONTROL order is not a dependency order. Resolve definition-owned
  // INSERTs first, from their referenced blocks outward, so model-space
  // INSERT expansion never snapshots an unresolved nested definition.
  std::set<RS_Block *> resolvedBlocks;
  std::set<RS_Block *> resolvingBlocks;
  const auto updateBlockInserts = [&](auto &&self, RS_Block *block) -> void {
    if (block == nullptr || resolvedBlocks.find(block) != resolvedBlocks.end())
      return;
    if (!resolvingBlocks.insert(block).second)
      return; // RS_Insert::update() will reject the reference cycle.
    for (RS_Entity *entity : *block) {
      if (entity == nullptr || entity->rtti() != RS2::EntityInsert)
        continue;
      self(self, static_cast<RS_Insert *>(entity)->getBlockForInsert());
    }
    block->updateInserts();
    resolvingBlocks.erase(block);
    resolvedBlocks.insert(block);
  };
  for (unsigned i = 0; i < graphic.countBlocks(); ++i)
    updateBlockInserts(updateBlockInserts, graphic.blockAt(i));
  graphic.updateInserts();
}

} // namespace

namespace {
class QFileInputBuffer final : public std::streambuf {
public:
  explicit QFileInputBuffer(QFile &file) : m_file(file) {
    setg(m_buffer.data(), m_buffer.data(), m_buffer.data());
  }

protected:
  int_type underflow() override {
    if (gptr() < egptr())
      return traits_type::to_int_type(*gptr());
    const qint64 read = m_file.read(m_buffer.data(), m_buffer.size());
    if (read <= 0)
      return traits_type::eof();
    setg(m_buffer.data(), m_buffer.data(), m_buffer.data() + read);
    return traits_type::to_int_type(*gptr());
  }

  pos_type seekoff(off_type offset, std::ios_base::seekdir direction,
                   std::ios_base::openmode mode) override {
    if (!(mode & std::ios_base::in) || (mode & std::ios_base::out))
      return pos_type(off_type(-1));
    const qint64 size = m_file.size();
    const qint64 current = m_file.pos() - (egptr() - gptr());
    const qint64 origin = direction == std::ios_base::beg ? 0 :
        direction == std::ios_base::cur ? current :
        direction == std::ios_base::end ? size : -1;
    if (origin < 0 || offset < -origin || offset > size - origin)
      return pos_type(off_type(-1));
    const qint64 position = origin + offset;
    if (!m_file.seek(position))
      return pos_type(off_type(-1));
    setg(m_buffer.data(), m_buffer.data(), m_buffer.data());
    return pos_type(position);
  }

  pos_type seekpos(pos_type position, std::ios_base::openmode mode) override {
    return seekoff(off_type(position), std::ios_base::beg, mode);
  }

private:
  QFile &m_file;
  std::array<char, 64 * 1024> m_buffer{};
};

class ByteArrayInputBuffer final : public std::streambuf {
public:
  explicit ByteArrayInputBuffer(const QByteArray &bytes)
      : empty('\0'), begin(const_cast<char *>(bytes.constData())), size(bytes.size()) {
    // streambuf requires mutable get pointers; this buffer has no output area.
    if (!begin)
      begin = &empty;
    setg(begin, begin, begin + size);
  }

protected:
  pos_type seekoff(off_type offset, std::ios_base::seekdir direction,
                   std::ios_base::openmode mode) override {
    if (!(mode & std::ios_base::in) || (mode & std::ios_base::out))
      return pos_type(off_type(-1));
    const off_type origin = direction == std::ios_base::beg ? 0 :
        direction == std::ios_base::cur ? gptr() - eback() :
        direction == std::ios_base::end ? size : -1;
    if (origin < 0 || offset < -origin || offset > size - origin)
      return pos_type(off_type(-1));
    const auto position = origin + offset;
    setg(begin, begin + position, begin + size);
    return pos_type(position);
  }

  pos_type seekpos(pos_type position, std::ios_base::openmode mode) override {
    return seekoff(off_type(position), std::ios_base::beg, mode);
  }

private:
  char empty;
  char *begin;
  off_type size;
};
} // namespace

void RS_FilterDXFRW::refreshDeferredOffsetInserts(RS_Graphic &graphic) {
  updateImportedInserts(graphic);
}

/**
 * Implementation of the method used for RS_Import to communicate
 * with this filter.
 *
 * @param g The m_graphic in which the entities from the m_file
 * will be created or the graphics from which the entities are
 * taken to be stored in a m_file.
 */
bool RS_FilterDXFRW::fileImport(RS_Graphic &g, const QString &file,
                                RS2::FormatType type) {
  m_sourceChangedDuringRead = false;
  if (file.startsWith(QLatin1Char(':')))
    return fileImportImpl(g, file, type, nullptr);

  const bool ownsImportContext = !m_directImportContext;
  if (ownsImportContext)
    m_directImportContext = std::make_shared<DirectImportContext>();
  const auto importContext = m_directImportContext;
  const auto resetImportContext = qScopeGuard([this, ownsImportContext] {
    if (ownsImportContext)
      m_directImportContext.reset();
  });

  const LC_FileIdentity sourceIdentity = LC_FileIdentity::capture(file);
  QFile inputFile(file);
  if (!sourceIdentity.valid || !inputFile.open(QIODevice::ReadOnly) ||
      inputFile.isSequential()) {
    m_errorCode = DRW::BAD_OPEN;
    return false;
  }
#if defined(Q_OS_UNIX) || defined(Q_OS_WIN)
  if (sourceIdentity.native.valid &&
      !sourceIdentity.matchesDescriptor(inputFile.handle())) {
    importContext->sourceChanged = true;
    m_sourceChangedDuringRead = true;
    m_errorCode = DRW::BAD_OPEN;
    return false;
  }
#endif
  importContext->sources.push_back({file, sourceIdentity});
  const bool imported = fileImportOpenFile(g, inputFile, type);
  if (inputFile.error() != QFileDevice::NoError ||
      (sourceIdentity.native.valid &&
       !sourceIdentity.matchesDescriptor(inputFile.handle()))) {
    importContext->sourceChanged = true;
  }
  if (ownsImportContext) {
    for (const auto &source : importContext->sources) {
      if (!source.identity.matches(source.path)) {
        importContext->sourceChanged = true;
        break;
      }
    }
  }
  if (importContext->sourceChanged) {
    m_sourceChangedDuringRead = true;
    m_errorCode = DRW::BAD_READ_FILE_HEADER;
    return false;
  }
  return imported;
}

bool RS_FilterDXFRW::fileImportOpenFile(RS_Graphic &g, QFile &input, RS2::FormatType type) {
  QFileInputBuffer buffer(input);
  std::istream stream(&buffer);
  return fileImportStream(g, input.fileName(), type, stream);
}

bool RS_FilterDXFRW::fileImportStream(RS_Graphic &g, const QString &logicalFile,
                                      RS2::FormatType type, std::istream &input) {
  return fileImportImpl(g, logicalFile, type, &input);
}

bool RS_FilterDXFRW::fileImportBytes(RS_Graphic &g, const QString &logicalFile,
                                     RS2::FormatType type, const QByteArray &bytes) {
  ByteArrayInputBuffer buffer(bytes);
  std::istream input(&buffer);
  return fileImportStream(g, logicalFile, type, input);
}

bool RS_FilterDXFRW::fileImportImpl(RS_Graphic &g, const QString &file,
                                    [[maybe_unused]] RS2::FormatType type, std::istream *input) {
  if (m_deferOffsetAdmission || m_offsetCurveCacheOnlyImport)
    return fileImportImplBody(g, file, type, input);

  std::shared_ptr<LC_OffsetImportBudget> budget;
  try {
    budget = std::make_shared<LC_OffsetImportBudget>();
  } catch (const std::bad_alloc &) {
    const bool previousCacheOnly = m_offsetCurveCacheOnlyImport;
    m_offsetCurveCacheOnlyImport = true;
    try {
      const bool imported = fileImportImplBody(g, file, type, input);
      m_offsetCurveCacheOnlyImport = previousCacheOnly;
      return imported;
    } catch (...) {
      m_offsetCurveCacheOnlyImport = previousCacheOnly;
      throw;
    }
  }

  const bool previousDefer = m_deferOffsetAdmission;
  const auto previousBudget = m_offsetImportBudget;
  m_deferOffsetAdmission = true;
  m_offsetImportBudget = budget;
  bool imported = false;
  try {
    imported = fileImportImplBody(g, file, type, input);
  } catch (...) {
    m_deferOffsetAdmission = previousDefer;
    m_offsetImportBudget = previousBudget;
    throw;
  }
  m_deferOffsetAdmission = previousDefer;
  m_offsetImportBudget = previousBudget;

  LC_OffsetImportSession::Outcome validation;
  const bool needsValidation = budget->carriers != 0;
  if (needsValidation)
    validation = LC_OffsetImportSession::validateExistingGraphic(g, std::move(budget));
  if (needsValidation && validation.downgraded != 0) {
    if (validation.diagnostics.empty()) {
      RS_DEBUG->print(RS_Debug::D_WARNING,
          "RS_FilterDXFRW: %zu offset carrier(s) retained as ordinary spline geometry",
          validation.downgraded);
    } else {
      const auto& diagnostic = validation.diagnostics.front();
      RS_DEBUG->print(RS_Debug::D_WARNING,
          "RS_FilterDXFRW: %zu offset carrier(s) retained as ordinary spline geometry; "
          "first diagnostic kind=%d reason=%d detail=%d item=%zu",
          validation.downgraded, static_cast<int>(diagnostic.kind),
          diagnostic.reason, diagnostic.detail, diagnostic.item);
    }
  }
  if (needsValidation && validation.status != LC_OffsetImportSession::Status::Complete)
    RS_DEBUG->print(RS_Debug::D_WARNING,
        "RS_FilterDXFRW: bounded worker validation did not complete; editable carriers were downgraded");
  refreshDeferredOffsetInserts(g);
  return imported;
}

bool RS_FilterDXFRW::fileImportImplBody(RS_Graphic &g, const QString &file,
                                    [[maybe_unused]] RS2::FormatType type, std::istream *input) {
  RS_DEBUG->print("RS_FilterDXFRW::fileImport");
  m_sourceChangedDuringRead = false;
  RS_DEBUG->print("DXFRW Filter: importing file '%s'...",
                  (const char *)QFile::encodeName(file));

  m_graphic = &g;
  m_currentContainer = m_graphic;
  m_offsetInputKind = OffsetInputKind::None;
  m_offsetInputVersion = DRW::UNKNOWNV;
  m_offsetInputCodePage = QStringLiteral("ANSI_1252");
  m_version = 0;
  m_versionStr.clear();
  const auto offsetInputGuard = qScopeGuard([this] {
    m_offsetInputKind = OffsetInputKind::None;
    m_offsetInputVersion = DRW::UNKNOWNV;
    m_offsetInputCodePage = QStringLiteral("ANSI_1252");
  });
  m_dummyContainer = new RS_EntityContainer(nullptr, true);
  // RAII: free the scratch container on every return path (success and the
  // BAD_VERSION / parse-failure early returns), not just the success path.
  struct DummyContainerGuard {
    RS_EntityContainer **p;
    ~DummyContainerGuard() {
      delete *p;
      *p = nullptr;
    }
  } dummyGuard{&m_dummyContainer};

  this->m_file = file;
  // Register the file being loaded into the XREF recursion guard so
  // A → B → A cycles are detected at depth 2 rather than depth 4.
  // Done via QFileInfo::absoluteFilePath() to match resolveXrefPath()
  // (which returns absolute paths). RAII-erased on return so failure
  // paths (BAD_VERSION, parse failure, etc.) don't leak the entry.
  const QString thisFileAbs = QFileInfo(file).absoluteFilePath();
  const bool stackInsertedSelf = m_xrefStack.insert(thisFileAbs).second;
  struct XrefStackGuard {
    std::set<QString> *stack = nullptr;
    QString key;
    bool owned = false;
    ~XrefStackGuard() {
      if (stack && owned)
        stack->erase(key);
    }
  } stackGuard{&m_xrefStack, thisFileAbs, stackInsertedSelf};
  // add some variables that need to be there for DXF drawings:
  m_graphic->addVariable("$DIMSTYLE", "Standard", 2);
  m_dimStyle = "Standard";
  m_codePage = "ANSI_1252";
  m_textStyle = "Standard";
  // reset library version
  m_isLibDxfRw = false;
  m_libDxfRwVersion = 0;
  m_dxflibMajor = 0;
  m_legacyHatchRadians = false;
  m_unsupportedDwgObjects.clear();
  m_graphic->dwgAdvancedMetadata().clear();
  // Clear per-import caches so a reused filter instance does not carry stale
  // (and, for m_blockHash, potentially dangling) state across imports. XREF
  // sub-imports use a separate child filter, so this never wipes parent state.
  m_blockHash.clear();
  m_importLayerCache.clear();
  m_importLayerRawCache.clear();
  m_mlineStyleCache.clear();
  m_underlayDefMap.clear();
  m_xrefBlockNames.clear();
  m_pendingDimStyleArrowRefs.clear();

#ifdef DWGSUPPORT
  if (type == RS2::FormatDWG || type == RS2::FormatDWG2004 ||
      type == RS2::FormatDWG2007 || type == RS2::FormatDWG2010 ||
      type == RS2::FormatDWG2013 || type == RS2::FormatDWG2018) {
    if (m_testBeforeDwgOpen) {
      auto hook = std::move(m_testBeforeDwgOpen);
      m_testBeforeDwgOpen = {};
      hook();
    }
    dwgR dwgr(QFile::encodeName(file));
    m_offsetInputKind = OffsetInputKind::Dwg;
    dwgr.setReadVersionObserver([](DRW::Version version, void* context) {
      auto* filter = static_cast<RS_FilterDXFRW*>(context);
      filter->m_offsetInputVersion = version;
      filter->m_version = versionIdForDwg(version);
    }, this);
    RS_DEBUG->print("RS_FilterDXFRW::fileImport: reading DWG file");
    if (RS_DEBUG->getLevel() == RS_Debug::D_DEBUGGING)
      dwgr.setDebug(DRW::DebugLevel::Debug);
    const auto dwgReadStart = std::chrono::steady_clock::now();
    bool success = input ? dwgr.readStream(*input, this, true) : dwgr.read(this, true);
    if (std::getenv("LC_IMPORT_BENCH") != nullptr) {
      const auto dwgReadMs =
          std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now() - dwgReadStart)
              .count();
      std::cerr << "[import-bench] dwg_read_ms=" << dwgReadMs << "\n";
    }
    // Capture the recognized version BEFORE acting on the result so
    // BAD_VERSION error reporting (printDwgError / lastError) can
    // name the format the user supplied. dwgR::version is set by
    // openFile() even on the BAD_VERSION fork.
    m_dwgVersion = dwgr.getVersion();
    // Persist the source version on the document so the export filter can
    // gate raw-replay (emit + CLASSES registration) on source==target.
    m_graphic->dwgAdvancedMetadata().setSourceDwgVersion(m_dwgVersion);
    // Save writes the drawing back in the version it was read in, if it can
    m_graphic->setFormatType(formatForDwgVersion(m_dwgVersion));
    RS_DEBUG->print("RS_FilterDXFRW::fileImport: reading DWG file: OK");
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("Opened DWG file version %1.")
            .arg(printDwgVersion(dwgr.getVersion())));
    std::cout << "DWG file version: "
              << printDwgVersion(dwgr.getVersion()).toStdString() << "\n";
    const size_t parseFailures = dwgr.getEntityParseFailures();
    if (parseFailures > 0) {
      RS_DIALOGFACTORY->commandMessage(
          QObject::tr("DWG load: %1 %2 had parse errors and were skipped. "
                      "Drawing loaded with the rest.")
              .arg(parseFailures)
              .arg(parseFailures == 1 ? QObject::tr("entity")
                                      : QObject::tr("entities")));
    }
    // A drawing that keeps the entries or the leftovers of erased block
    // records is readable, but it is not a clean one: say so, rather than
    // leaving the user to wonder why the entity count above is not zero.
    const size_t danglingBlockRecords = dwgr.getDanglingBlockRecords();
    if (danglingBlockRecords > 0) {
      RS_DIALOGFACTORY->commandMessage(
          QObject::tr("DWG load: the block table lists %n block record(s) "
                      "that the file does not contain (erased). They were "
                      "skipped.",
                      "", static_cast<int>(danglingBlockRecords)));
    }
    const size_t orphanedEntities = dwgr.getOrphanedEntities();
    if (orphanedEntities > 0) {
      RS_DIALOGFACTORY->commandMessage(
          QObject::tr("DWG load: %n entity(ies) belonged to block records "
                      "that no longer exist (erased) and were skipped.",
                      "", static_cast<int>(orphanedEntities)));
    }
    // Vendor-extension custom classes (AutoCAD Mechanical AmgStdPart aka
    // STDPART2D, AcmBomRow, etc.) whose proprietary geometry libdxfrw
    // can't decode.  Surface the top breakdown so the user knows what's
    // missing rather than silently rendering a partial drawing.
    const auto skipped = dwgr.getSkippedCustomClasses();
    if (!skipped.empty()) {
      size_t totalSkipped = 0;
      std::vector<std::pair<QString, size_t>> sorted;
      sorted.reserve(skipped.size());
      for (const auto &kv : skipped) {
        totalSkipped += kv.second;
        sorted.emplace_back(QString::fromStdString(kv.first), kv.second);
      }
      std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
        return a.second > b.second;
      });
      QStringList top;
      const size_t showN = std::min<size_t>(3, sorted.size());
      for (size_t i = 0; i < showN; ++i)
        top << QString("%1×%2").arg(sorted[i].second).arg(sorted[i].first);
      QString breakdown = top.join(QLatin1String(", "));
      if (sorted.size() > showN)
        breakdown += QObject::tr(", and %n more class(es)", "",
                                 static_cast<int>(sorted.size() - showN));
      RS_DIALOGFACTORY->commandMessage(
          QObject::tr(
              "DWG load: %1 vendor-extension entities not rendered (%2). "
              "These are typically AutoCAD Mechanical or other "
              "vertical-product "
              "custom classes that libdxfrw cannot decode.")
              .arg(totalSkipped)
              .arg(breakdown));
    }
    const auto unsupportedObjects = dwgr.getSkippedUnsupportedObjects();
    if (!unsupportedObjects.empty()) {
      size_t totalSkipped = 0;
      std::vector<std::pair<QString, size_t>> sorted;
      sorted.reserve(unsupportedObjects.size());
      for (const auto &kv : unsupportedObjects) {
        totalSkipped += kv.second;
        sorted.emplace_back(QString::fromStdString(kv.first), kv.second);
      }
      std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
        return a.second > b.second;
      });
      QStringList top;
      const size_t showN = std::min<size_t>(3, sorted.size());
      for (size_t i = 0; i < showN; ++i)
        top << QString("%1×%2").arg(sorted[i].second).arg(sorted[i].first);
      QString breakdown = top.join(QLatin1String(", "));
      if (sorted.size() > showN)
        breakdown += QObject::tr(", and %n more object type(s)", "",
                                 static_cast<int>(sorted.size() - showN));
      RS_DIALOGFACTORY->commandMessage(
          QObject::tr("DWG load: %1 unsupported metadata object(s) skipped "
                      "(%2). Drawing geometry may still be complete.")
              .arg(totalSkipped)
              .arg(breakdown));
    }
    RS_DEBUG->print("DWG read summary: %d entities, %d blocks, error=%d",
                    m_graphic ? m_graphic->count() : -1,
                    m_graphic ? m_graphic->countBlocks() : -1, dwgr.getError());
    int lastError = dwgr.getError();
    if (false == success) {
      printDwgError(lastError);
      RS_DEBUG->print(RS_Debug::D_WARNING, "Cannot open DWG file '%s'.",
                      (const char *)QFile::encodeName(file));
      m_errorCode = dwgr.getError();
      if (!m_deferOffsetAdmission) updateImportedInserts(*m_graphic);
      return false;
    }
    m_graphic->dwgAdvancedMetadata().markVportsImported();
  } else {
#endif

    // A caller may explicitly accept a partial import via RS_FileIO's error
    // callback. Protect the original before parsing, not only on full success.
    if (m_dxfTextEncoding == RS2::DxfTextEncoding::LegacyLibreCadUtf8)
      m_graphic->setDxfRecoverySourceFile(QFileInfo(file).absoluteFilePath());
    m_dxfR = new dxfRW(QFile::encodeName(file));
    m_offsetInputKind = OffsetInputKind::Dxf;
    m_dxfR->setDxfTextEncoding(
        m_dxfTextEncoding == RS2::DxfTextEncoding::LegacyLibreCadUtf8
            ? DRW::DxfTextEncoding::LegacyLibreCadUtf8
            : DRW::DxfTextEncoding::Declared);

    RS_DEBUG->print("RS_FilterDXFRW::fileImport: reading file");
    if (RS_Debug::D_DEBUGGING == RS_DEBUG->getLevel()) {
      m_dxfR->setDebug(DRW::DebugLevel::Debug);
    }
    bool success{false};
    if (input) {
      success = m_dxfR->readStream(this, true, *input);
    } else if (file.startsWith(":")) {
      // load content from resources. It SHOULD be present in resource!
      QFile resourceFile(file);
      if (resourceFile.open(QIODevice::ReadOnly)) {
        QByteArray contentString = resourceFile.readAll();
        resourceFile.close();
        std::string content = contentString.toStdString();
        success = m_dxfR->readAscii(this, true, content);
      }
    } else {
      success = m_dxfR->read(this, true);
    }
    RS_DEBUG->print("RS_FilterDXFRW::fileImport: reading file: OK");
    if (success) {
      std::cout << "DXF file version: "
                << printDwgVersion(m_dxfR->getSourceVersion()).toStdString() << "\n";
      // Save writes the drawing back in the version it was read in, if it can
      m_graphic->setFormatType(formatForDxfVersion(m_dxfR->getSourceVersion()));
      // The whole file, so every TABLES entry including BLOCK_RECORD, has now
      // been read while m_dxfR (and its reading context) is still alive.
      resolvePendingDimStyleArrowBlocks();
      // The VPORT records are the file's own, as those of a DWG are. The DWG
      // writer refuses an "*Active" record that no reader delivered.
      m_graphic->dwgAdvancedMetadata().markVportsImported();
    }
    // graphic->setAutoUpdateBorders(true);

    if (false == success) {
      RS_DEBUG->print(RS_Debug::D_WARNING, "Cannot open DXF file '%s'.",
                      (const char *)QFile::encodeName(file));
      m_errorCode = m_dxfR->getError();
      delete m_dxfR;
      if (!m_deferOffsetAdmission) updateImportedInserts(*m_graphic);
      return false;
    } else {
      delete m_dxfR;
    }
#ifdef DWGSUPPORT
  }
#endif

  /*set current layer */
  auto cl = m_graphic->findLayer(m_graphic->getVariableString("$CLAYER", "0"));
  if (cl) {
    // require to notify; as saved, also when it is hidden or locked
    m_graphic->restoreActiveLayer(cl);
  }
  RS_DEBUG->print("RS_FilterDXFRW::fileImport: updating inserts");
  const auto updateInsertsStart = std::chrono::steady_clock::now();
  if (!m_deferOffsetAdmission) updateImportedInserts(*m_graphic);
  if (std::getenv("LC_IMPORT_BENCH") != nullptr) {
    const auto updateInsertsMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - updateInsertsStart)
            .count();
    int modelInserts = 0;
    for (RS_Entity *e : *m_graphic) {
      if (e != nullptr && e->rtti() == RS2::EntityInsert)
        ++modelInserts;
    }
    std::cerr << "[import-bench] updateInserts_ms=" << updateInsertsMs
              << " blocks=" << m_graphic->countBlocks()
              << " model_entities=" << m_graphic->count()
              << " model_inserts=" << modelInserts << "\n";
  }

  // Orphan XREF detection. An XREF block whose contents were embedded
  // is still invisible in modelspace unless something INSERTs it.
  // AutoCAD typically renders these through a paper-space layout
  // viewport, which LibreCAD doesn't implement, so the user should
  // know why the externally-referenced geometry isn't visible.
  // Only run for the outer fileImport (m_xrefStack empty); skip when
  // recursively loading an XREF source.
  if (m_xrefStack.empty() && !m_xrefBlockNames.empty()) {
    std::set<QString> referenced;
    for (auto *e : *m_graphic) {
      if (e && e->rtti() == RS2::EntityInsert) {
        referenced.insert(static_cast<RS_Insert *>(e)->getName());
      }
    }
    QStringList orphans;
    for (const QString &xrefName : m_xrefBlockNames) {
      if (!referenced.count(xrefName))
        orphans << xrefName;
    }
    if (!orphans.isEmpty()) {
      RS_DIALOGFACTORY->commandMessage(
          QObject::tr("DWG/DXF load: %1 XREF block(s) (%2) loaded but not "
                      "INSERTed into modelspace. Their externally-referenced "
                      "geometry won't be visible — AutoCAD typically renders "
                      "these through a paper-space layout viewport, which "
                      "LibreCAD doesn't render.")
              .arg(orphans.size())
              .arg(orphans.join(QStringLiteral(", "))));
    }
  }

  // Count pattern hatches whose density guard tripped and tint-fill them in
  // model-space, every block and every top-level insert's direct children.
  // One summary message per import, so the user is told that some fills are
  // shown as tints rather than pattern lines.
  const auto denseFromHatch = [](const RS_Entity* e) -> bool {
    if (e == nullptr || e->rtti() != RS2::EntityHatch) return false;
    const auto* h = static_cast<const RS_Hatch*>(e);
    return h->getUpdateError() == RS_Hatch::HATCH_TOO_DENSE;
  };
  int tooDenseCount = 0;
  if (m_graphic != nullptr) {
    for (const RS_Entity* en : std::as_const(*m_graphic)) {
      if (denseFromHatch(en)) ++tooDenseCount;
      if (en != nullptr && en->rtti() == RS2::EntityInsert) {
        const auto* ins = static_cast<const RS_EntityContainer*>(en);
        for (const RS_Entity* child : std::as_const(*ins)) {
          if (denseFromHatch(child)) ++tooDenseCount;
        }
      }
    }
    for (unsigned i = 0; i < m_graphic->countBlocks(); ++i) {
      const RS_Block* blk = m_graphic->blockAt(i);
      if (blk == nullptr) continue;
      for (const RS_Entity* en : std::as_const(*blk)) {
        if (denseFromHatch(en)) ++tooDenseCount;
      }
    }
  }
  if (tooDenseCount > 0) {
    RS_DIALOGFACTORY->commandMessage(
        LC_HatchDensityText::importSummary(tooDenseCount));
  }

  RS_DEBUG->print("RS_FilterDXFRW::fileImport OK");
  return true;
}

/**
 * Implementation of the method which handles layers.
 */
RS_Layer *
RS_FilterDXFRW::importLayerForEntity(const QString &layName,
                                     const std::string &rawLayerName) {
  // Fast path: most entities repeat one of a handful of distinct layer
  // names, so a raw-string hit here skips the NFC-normalization pass below
  // entirely. A raw-key hit can only return a layer that was itself
  // resolved (and validated) via the normalized-key path below for this
  // exact byte-identical string, so there is no correctness difference
  // from a miss -- just a skipped normalization.
  auto rawCached = m_importLayerRawCache.constFind(layName);
  if (rawCached != m_importLayerRawCache.constEnd())
    return rawCached.value();

  const QString key = layName.normalized(QString::NormalizationForm_C);
  auto cached = m_importLayerCache.constFind(key);
  if (cached != m_importLayerCache.constEnd()) {
    m_importLayerRawCache.insert(layName, cached.value());
    return cached.value();
  }

  RS_Layer *layer = m_graphic->findLayer(layName);
  if (layer == nullptr) {
    DRW_Layer lay;
    lay.name = rawLayerName;
    addLayer(lay);
    layer = m_graphic->findLayer(layName);
  }
  if (layer != nullptr) {
    m_importLayerCache.insert(key, layer);
    m_importLayerRawCache.insert(layName, layer);
  }
  return layer;
}

namespace {
template <typename T>
bool canCreatePlanarEntity(const T &entity, const char *typeName) {
  if (hasNormalizedAxialExtrusion(entity))
    return true;
  RS_DEBUG->print(RS_Debug::D_WARNING,
                  "RS_FilterDXFRW::%s: skipped non-axial extrusion", typeName);
  return false;
}

} // namespace

using std::map;
/**
 * Sets the header variables from the DXF file.
 */
void RS_FilterDXFRW::addHeader(const DRW_Header *data) {
  if (data == nullptr || m_currentContainer == nullptr ||
      m_currentContainer->rtti() != RS2::EntityGraphic) {
    return;
  }
  RS_Graphic *container = static_cast<RS_Graphic *>(m_currentContainer);

  // Capture origin before merging: an absent source variable must not inherit
  // a previous drawing's version or text codec from the destination graphic.
  if (m_offsetInputKind == OffsetInputKind::Dxf) {
    m_offsetInputVersion = DRW::UNKNOWNV;
    const auto incoming = data->vars.find("$ACADVER");
    if (incoming != data->vars.end() && incoming->second &&
        incoming->second->type() == DRW_Variant::STRING && incoming->second->content.s)
      for (const auto &entry : DRW::dwgVersionStrings)
        if (*incoming->second->content.s == entry.first)
          m_offsetInputVersion = entry.second;
  }
  m_offsetInputCodePage = QStringLiteral("ANSI_1252");
  auto incomingPage = data->vars.find("$DWGCODEPAGE");
  if (incomingPage == data->vars.end()) incomingPage = data->vars.find("DWGCODEPAGE");
  if (incomingPage != data->vars.end() && incomingPage->second &&
      incomingPage->second->type() == DRW_Variant::STRING && incomingPage->second->content.s)
    m_offsetInputCodePage = QString::fromUtf8(*incomingPage->second->content.s);

  // initialize units vars if not are present in dxf file - they will be
  // overriden if they are present
  m_graphic->addVariable("$LUNITS", 2, 70);
  m_graphic->addVariable("$LUPREC", 4, 70);
  m_graphic->addVariable("$AUNITS", 0, 70);
  m_graphic->addVariable("$AUPREC", 4, 70);
  // initialize points drawing style vars if not present in dxf file
  m_graphic->addVariable("$PDMODE", LC_DEFAULTS_PDMode, DXF_FORMAT_GC_VarName);
  m_graphic->addVariable("$PDSIZE", LC_DEFAULTS_PDSize, DXF_FORMAT_GC_VarName);
  m_graphic->addVariable("$JOINSTYLE", 1, DXF_FORMAT_GC_JoinStyle);
  m_graphic->addVariable("$ENDCAPS", 1, DXF_FORMAT_GC_Endcaps);

  for (auto it = data->vars.begin(); it != data->vars.end(); ++it) {
    QString key = QString::fromStdString((*it).first);
    // DWG-read header vars arrive under bare keys (e.g. "LUPREC"), while the
    // app (and the DXF path) query them $-prefixed ("$LUPREC"). Normalize
    // here so DWG-stored vars are reachable. DXF keys already start with '$'
    // (drw_header.cpp), so the guard makes this a no-op for that path and
    // prevents double-prefixing ("$$ACADVER").
    if (!key.startsWith('$')) {
      key.prepend('$');
    }
    DRW_Variant *var = (*it).second;
    if (var == nullptr)
      continue;
    switch (var->type()) {
    case DRW_Variant::COORD:
      if (var->content.v != nullptr && std::isfinite(var->content.v->x) &&
          std::isfinite(var->content.v->y) &&
          std::isfinite(var->content.v->z)) {
        container->addVariable(
            key,
            RS_Vector(var->content.v->x, var->content.v->y, var->content.v->z),
            var->code());
      }
      break;
    case DRW_Variant::STRING:
      if (var->content.s != nullptr)
        container->addVariable(key, QString::fromUtf8(var->content.s->c_str()),
                               var->code());
      break;
    case DRW_Variant::INTEGER:
      container->addVariable(key, var->content.i, var->code());
      break;
    case DRW_Variant::DOUBLE:
      if (std::isfinite(var->content.d))
        container->addVariable(key, var->content.d, var->code());
      break;
    default:
      break;
    }
  }

  for (auto it = data->customVars.begin(); it != data->customVars.end(); ++it) {
    QString key = QString::fromStdString(it->first);
    const DRW_Variant *var = it->second;
    if (var != nullptr && var->type() == DRW_Variant::STRING &&
        var->content.s != nullptr) {
      container->addCustomProperty(key,
                                   QString::fromUtf8(var->content.s->c_str()));
    }
  }

  m_codePage = m_graphic->getVariableString("$DWGCODEPAGE", "ANSI_1252");
  m_textStyle = m_graphic->getVariableString("$TEXTSTYLE", "Standard");
  m_dimStyle = m_graphic->getVariableString("$DIMSTYLE", "Standard");

  QString acadver = m_graphic->getVariableString("$ACADVER", "");
  m_versionStr = acadver;
  acadver.replace(QRegularExpression("[a-zA-Z]"), "");
  bool ok;
  const int parsedVersion = acadver.toInt(&ok);
  // DWG entity layouts follow the opened file rather than an inconsistent
  // or absent header variable.
  if (m_offsetInputKind != OffsetInputKind::Dwg || m_version == 0) {
    if (ok) m_version = parsedVersion;
    else if (m_version == 0) m_version = 1021;
  }

  // detect if dxf lib are a old dxflib or libdxfrw < 0.5.4 (used to correct
  // mtext alignment)
  m_oldMText = false;
  m_isLibDxfRw = false;
  m_libDxfRwVersion = 0;
  m_dxflibMajor = 0;
  m_legacyHatchRadians = false;
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
  constexpr auto option = Qt::SkipEmptyParts;
#else
  auto option = QString::SkipEmptyParts;
#endif
  QStringList commentList =
      QString::fromStdString(data->getComments()).split('\n', option);
  for (const auto &commentLine : std::as_const(commentList)) {
    QStringList commentWords = commentLine.split(' ', option);
    if (0 < commentWords.size()) {
      if ("dxflib" == commentWords.at(0)) {
        m_oldMText = true;
        // Record the dxflib major version so the hatch-angle reader can
        // tell LibreCAD 1.x / QCAD 2 (raw radians) from QCAD 3 (degrees).
        if (1 < commentWords.size()) {
          m_dxflibMajor = commentWords.at(1).section('.', 0, 0).toInt();
        }
        break;
      }
      if ("dxfrw" == commentWords.at(0)) {
        if (1 < commentWords.size()) {
          const QStringList libVersionList =
              commentWords.at(1).split('.', option);
          if (2 < libVersionList.size()) {
            m_isLibDxfRw = true;
            m_libDxfRwVersion = LIBDXFRW_VERSION(libVersionList.at(0).toInt(),
                                                 libVersionList.at(1).toInt(),
                                                 libVersionList.at(2).toInt());
            if (m_libDxfRwVersion < LIBDXFRW_VERSION(0, 5, 4)) {
              m_oldMText = true;
            }
          }
        }
        break;
      }
    }
  }
  // Legacy writers stored DXF hatch angle 52 raw. Every LibreCAD 2.x file
  // (dxfrw < 0.6.4) and every dxflib 1.x / 2.x file; the standalone fork's
  // 2.0.0 keeps raw too. Everything else, including bare "dxfrw" and
  // dxflib 3+ (QCAD 3), is a degree writer.
  m_legacyHatchRadians =
      (1 <= m_dxflibMajor && m_dxflibMajor <= 2)
      || (m_isLibDxfRw
          && (m_libDxfRwVersion < kFirstDegreeHatchWriter
              || m_libDxfRwVersion == kRawHatchForkVersion));
}

double RS_FilterDXFRW::importedHatchAngle(double drwAngle, bool legacyRadians,
                                          bool solid) {
  // libdxfrw now hands every DXF 52 value in radians (= raw / ARAD). Solids
  // have no geometric angle, so leave them alone except for the normalisation
  // that setAngle() applies.
  double a = drwAngle;
  if (legacyRadians && !solid) {
    // The number that stood in group 52 before libdxfrw's divide: use it for
    // the tie-break of the three cases below.
    const double x = drwAngle * ARAD;
    if (std::fabs(x) <= 2.0 * M_PI + 1.0e-9) {
      // Within [-2pi, 2pi]: legacy LibreCAD/QCAD2 radians stored raw.
      a = x;
    } else {
      // "Nice degrees" (a multiple of 0.5 deg) that is not already a nice
      // radian value marks a DWG-origin radian value above 2pi (e.g. 7.854
      // = 450 deg). Keep that interpretation.
      const auto isNiceDegrees = [](double v) {
        return std::fabs(v - 0.5 * std::round(2.0 * v)) <= 1.0e-6;
      };
      if (isNiceDegrees(x * ARAD) && !isNiceDegrees(x)) {
        a = x;
      }
      // else: a degree value an older LibreCAD read raw and saved again.
      // libdxfrw already divided by ARAD, so keep a = drwAngle.
    }
  }
  return RS_Math::correctAngle(a);
}

bool RS_FilterDXFRW::replaysInDxfExport(const DRW::Version source) const {
  return source == DRW::UNKNOWNV || source == m_dxfExportVersion;
}

/**
 * @return The handle an entity or table record names @p source by in the DXF
 * being written: the handle the object is written under, or 0 if it is not
 * written. Outside a DXF write, @p source itself.
 */
std::uint32_t RS_FilterDXFRW::dxfReference(std::uint32_t source) const {
  if (m_dxfW == nullptr || source == 0)
    return source;
  // Entities are written under fresh handles, all taken before the first
  // entity is written; a handle several entities share names none of them.
  const DRW_WritingContext *context = m_dxfW->getWritingContext();
  if (context->ambiguousSourceHandles.count(source) != 0)
    return 0;
  const auto entity = context->sourceHandleToMintedMap.find(source);
  if (entity != context->sourceHandleToMintedMap.end())
    return entity->second;
  const bool codecWritesIt = source == 0xCu || source == 0xDu;
  if (m_dxfDroppedReferenceHandles.count(source) != 0 ||
      (m_dxfSuppressedObjectHandles.count(source) != 0 && !codecWritesIt))
    return 0;
  return m_dxfW->remapHandle(source);
}

/**
 * @return Pen with the same attributes as 'attrib'.
 */
RS_Pen RS_FilterDXFRW::attributesToPen(const DRW_Layer *att) const {
  RS_Color col;
  if (att->color24 >= 0) {
    col = RS_Color(att->color24 >> 16, att->color24 >> 8 & 0xFF,
                   att->color24 & 0xFF);
  } else {
    // negative: the layer is turned off (addLayer())
    col = LC_ColorNumbers::numberToColor(std::abs(att->color));
  }
  if (!att->colorName.empty()) {
    col.setColorName(QString::fromUtf8(att->colorName.c_str()));
  }

  // Blanks alone stay solid here: a layer cannot be ByLayer.
  const QString lineType = QString::fromUtf8(att->lineType.c_str());
  RS_Pen pen(col, numberToWidth(att->lWeight),
             LC_LineTypeNames::nameToLineType(lineType));
  if (!lineType.trimmed().isEmpty())
    pen.setLineTypeName(lineType);
  return pen;
}

void RS_FilterDXFRW::add3dFace(const DRW_3Dface &data) {
  RS_DEBUG->print("RS_FilterDXFRW::add3dFace");
  RS_PolylineData d(RS_Vector(false), RS_Vector(false), !data.invisibleflag);
  auto *polyline = new RS_Polyline(m_currentContainer, d);
  setEntityAttributes(polyline, &data);
  RS_Vector v1(data.basePoint.x, data.basePoint.y);
  RS_Vector v2(data.secPoint.x, data.secPoint.y);
  RS_Vector v3(data.thirdPoint.x, data.thirdPoint.y);
  RS_Vector v4(data.fourPoint.x, data.fourPoint.y);

  polyline->addVertex(v1, 0.0);
  polyline->addVertex(v2, 0.0);
  polyline->addVertex(v3, 0.0);
  polyline->addVertex(v4, 0.0);

  // F2 sidecar: the RS_Polyline drops Z + the invisible-edge flags, so store
  // all 4 corners with Z and the flag (code 70) for native 3DFACE rebuild.
  std::vector<std::shared_ptr<DRW_Variant>> payload;
  payload.push_back(std::make_shared<DRW_Variant>(
      1010, DRW_Coord(data.basePoint.x, data.basePoint.y, data.basePoint.z)));
  payload.push_back(std::make_shared<DRW_Variant>(
      1011, DRW_Coord(data.secPoint.x, data.secPoint.y, data.secPoint.z)));
  payload.push_back(std::make_shared<DRW_Variant>(
      1012,
      DRW_Coord(data.thirdPoint.x, data.thirdPoint.y, data.thirdPoint.z)));
  payload.push_back(std::make_shared<DRW_Variant>(
      1013, DRW_Coord(data.fourPoint.x, data.fourPoint.y, data.fourPoint.z)));
  payload.push_back(
      std::make_shared<DRW_Variant>(1070, std::int32_t{data.invisibleflag}));
  appendTypeSidecar(polyline, k3dFaceMarker, std::move(payload));

  m_currentContainer->addEntity(polyline);
}

void RS_FilterDXFRW::addMesh(const DRW_Mesh &data) {
  RS_DEBUG->print("RS_FilterDXFRW::addMesh: %zu vertices, %zu faces",
                  data.vertices.size(), data.faces.size());
  // Render the base-cage faces as closed polylines (LibreCAD is 2D; Z dropped,
  // matching add3dFace). Each face is a list of vertex indices into vertices[].
  for (const auto &face : data.faces) {
    if (face.size() < 2)
      continue;
    RS_PolylineData d(RS_Vector(false), RS_Vector(false), /*closed=*/true);
    auto *polyline = new RS_Polyline(m_currentContainer, d);
    setEntityAttributes(polyline, &data);
    bool any = false;
    for (std::int32_t idx : face) {
      if (idx < 0 || static_cast<size_t>(idx) >= data.vertices.size())
        continue;
      const DRW_Coord &v = data.vertices[static_cast<size_t>(idx)];
      polyline->addVertex(RS_Vector(v.x, v.y), 0.0);
      any = true;
    }
    if (any)
      m_currentContainer->addEntity(polyline);
    else
      delete polyline;
  }
}

void RS_FilterDXFRW::addComment(const char *) {
  RS_DEBUG->print("RS_FilterDXF::addComment(const char*) not yet implemented.");
}

void RS_FilterDXFRW::addPlotSettings(const DRW_PlotSettings *data) {
  if (m_graphic == nullptr || data == nullptr)
    return;
  m_graphic->dwgAdvancedMetadata().addPlotSettings(*data);
  LC_PlotSettings *ps = m_graphic->getPlotSettings();
  if (ps == nullptr)
    return;
  if (m_graphic->dwgAdvancedMetadata().plotSettings().size() == 1) {
    const double scale = m_graphic->getVariableDouble("$PSVPSCALE", 0.0);
    ps->setManualPrintLayout(hasManualPrintLayout(*data) &&
                             std::isfinite(scale) && scale >= 1.0e-6);
  } else if (ps->hasManualPrintLayout()) {
    // The DXF writer applies the active layout to the first record only.
    // Keep later setups in metadata without replacing its pages or margins.
    return;
  }
  // fixme - review and rework this. It should not be stored there from DXF
  // point of view! may be use current style name instead of view name..?
  ps->setPagesNum(QString::fromStdString(data->plotViewName));
  ps->setMarginsInMm(data->marginLeft, data->marginTop, data->marginRight,
                     data->marginBottom);

  ps->setPaperWidthMm(data->paperWidth);
  ps->setPaperHeightMm(data->paperHeight);
  ps->setCustomPrintScaleDrawingUnitsDenominator(data->drawingUnits);
  ps->setCustomPrintScalePaperUnitsNumerator(data->realWorldUnits);
  ps->setOriginOffsetXMm(data->paperImageOriginX);
  ps->setOriginOffsetYMm(data->paperImageOriginY);
  ps->setPlotWindowLowerLeftX(data->windowMinX);
  ps->setPlotWindowLowerLeftY(data->windowMinY);
  ps->setPlotWindowUpperRightX(data->windowMaxX);
  ps->setPlotWindowUpperRightY(data->windowMaxY);
  ps->setPlotType(data->plotType);
  ps->setPlotLayoutFlag(data->plotLayoutFlags);
  ps->setPlotPaperUnits(data->paperUnits);
  ps->setPlotRotation(data->plotRotation);
  ps->setStandardScaleType(data->scaleType);
  ps->setShadePlotMode(data->shadePlotMode);
  ps->setShadePlotResolutionMode(data->shadePlotResLevel);
  ps->setShadePlotCustomDpi(data->shadePlotCustomDPI);

  ps->setStandardScaleFactor(data->scaleFactor);
  ps->setPaperImageOriginX(data->paperImageOriginX);
  ps->setPaperImageOriginY(data->paperImageOriginY);

  ps->setPaperSizeName(QString::fromStdString(data->paperSize));
  ps->setCurrentStyleName(QString::fromStdString(data->currentStyleSheet));
}

namespace {
// The DXF/DWG line-weight encoding and LibreCAD's RS2::LineWidth are a
// one-to-one mapping. numberToWidth() and widthToNumber() are the two
// directions of it; they used to be a pair of 27-case switches that had to be
// kept in step by hand, so state the pairs once here instead.
struct LineWidthPair {
    DRW_LW_Conv::lineWidth drw;
    RS2::LineWidth rs;
};

constexpr LineWidthPair kLineWidthPairs[] = {
    {DRW_LW_Conv::widthByLayer, RS2::WidthByLayer},
    {DRW_LW_Conv::widthByBlock, RS2::WidthByBlock},
    {DRW_LW_Conv::widthDefault, RS2::WidthDefault},
    {DRW_LW_Conv::width00, RS2::Width00},
    {DRW_LW_Conv::width01, RS2::Width01},
    {DRW_LW_Conv::width02, RS2::Width02},
    {DRW_LW_Conv::width03, RS2::Width03},
    {DRW_LW_Conv::width04, RS2::Width04},
    {DRW_LW_Conv::width05, RS2::Width05},
    {DRW_LW_Conv::width06, RS2::Width06},
    {DRW_LW_Conv::width07, RS2::Width07},
    {DRW_LW_Conv::width08, RS2::Width08},
    {DRW_LW_Conv::width09, RS2::Width09},
    {DRW_LW_Conv::width10, RS2::Width10},
    {DRW_LW_Conv::width11, RS2::Width11},
    {DRW_LW_Conv::width12, RS2::Width12},
    {DRW_LW_Conv::width13, RS2::Width13},
    {DRW_LW_Conv::width14, RS2::Width14},
    {DRW_LW_Conv::width15, RS2::Width15},
    {DRW_LW_Conv::width16, RS2::Width16},
    {DRW_LW_Conv::width17, RS2::Width17},
    {DRW_LW_Conv::width18, RS2::Width18},
    {DRW_LW_Conv::width19, RS2::Width19},
    {DRW_LW_Conv::width20, RS2::Width20},
    {DRW_LW_Conv::width21, RS2::Width21},
    {DRW_LW_Conv::width22, RS2::Width22},
    {DRW_LW_Conv::width23, RS2::Width23},
};

// The pair of switches this table replaced could not carry a duplicate case
// label - the compiler rejected it.  Keep that guarantee here: both lookups
// return the first matching row, so a repeated value on either side would
// silently shadow a later one instead of failing the build.
constexpr bool lineWidthPairsAreOneToOne() {
    constexpr std::size_t count =
        sizeof(kLineWidthPairs) / sizeof(kLineWidthPairs[0]);
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = i + 1; j < count; ++j) {
            if (kLineWidthPairs[i].drw == kLineWidthPairs[j].drw
                || kLineWidthPairs[i].rs == kLineWidthPairs[j].rs)
                return false;
        }
    }
    return true;
}

static_assert(lineWidthPairsAreOneToOne(),
              "kLineWidthPairs: every DRW_LW_Conv::lineWidth and every "
              "RS2::LineWidth may appear once, so neither direction of the "
              "lookup can shadow a later row");
} // namespace

/**
 * Converts a DRW_LW_Conv::lineWidth into a RS2::LineWidth.
 */
RS2::LineWidth RS_FilterDXFRW::numberToWidth(DRW_LW_Conv::lineWidth lw) {
  for (const LineWidthPair &pair : kLineWidthPairs) {
    if (pair.drw == lw)
      return pair.rs;
  }
  return RS2::WidthDefault;
}

/**
 * Converts a RS2::LineWidth into an DRW_LW_Conv::lineWidth.
 */
DRW_LW_Conv::lineWidth RS_FilterDXFRW::widthToNumber(RS2::LineWidth width) {
  for (const LineWidthPair &pair : kLineWidthPairs) {
    if (pair.rs == width)
      return pair.drw;
  }
  return DRW_LW_Conv::widthDefault;
}

namespace {
/**
 * Converts a native unicode string into a DXF encoded string.
 *
 * DXF endoding includes the following special sequences:
 * - %%%c for a diameter sign
 * - %%%d for a degree sign
 * - %%%p for a plus/minus sign
 *
 * @param paragraphBreaks A line feed is the MTEXT paragraph break "\P".
 *   Single-line text has no such code: its line feed is a control character
 *   like any other.
 */
QString dxfEncodedString(const QString &str, const bool caretCodes,
                         const bool paragraphBreaks) {
  QString res;
  res.reserve(str.length() + 16);

  for (const QChar &qchar : str) {
    switch (qchar.unicode()) {
    case 0x0A:
      if (paragraphBreaks) {
        res.append(uR"(\P)");
      } else if (caretCodes) {
        res.append(u"^J");
      } else {
        res.append(qchar);
      }
      break;
    case 0x5E: // '^' starts a caret code (toNativeString); "^ " is a literal one
      if (caretCodes) {
        res.append(u"^ ");
      } else {
        res.append(qchar);
      }
      break;
    case 0x2205:
    case 0x2300:
      res.append(u"%%C");
      break;
    case 0x00B0:
      res.append(u"%%D");
      break;
    case 0x00B1:
      res.append(u"%%P");
      break;
    default:
      if (caretCodes && qchar.unicode() < 0x20) { // control character: caret code, ^I for TAB
        res.append(QChar(0x5E));
        res.append(QChar(static_cast<ushort>(qchar.unicode() + 0x40)));
      } else {
        res.append(qchar);
      }
      break;
    }
  }
  return res;
}

/**
 * Decodes the caret codes of a DXF text value. AutoCAD caret convention:
 * ^X → chr((X-64) mod 126); ^Space → '^' literal. Mirrors ezdxf
 * tools/text.py:501, so ^J is LF, ^M is CR and ^I is TAB.
 */
QString decodeCaretCodes(const QString &text) {
  QString decoded;
  decoded.reserve(text.size());
  for (int k = 0; k < text.size(); ++k) {
    const QChar ch = text.at(k);
    if (ch.unicode() == 0x5E /* '^' */ && k + 1 < text.size()) {
      const QChar nx = text.at(k + 1);
      if (nx.unicode() == 0x20) {
        decoded.append(QChar(0x5E)); // ^space → literal ^
      } else {
        const int code = (static_cast<int>(nx.unicode()) - 64) % 126;
        decoded.append(
            QChar(static_cast<ushort>(code < 0 ? code + 126 : code)));
      }
      ++k; // consume the X
    } else {
      decoded.append(ch);
    }
  }
  return decoded;
}

/**
 * Replaces the diameter / degree / plus-minus codes — a case-insensitive
 * match of %%c / %%C etc. — by their signs.
 * (RLZ: Empty_set is 0x2205, diameter is 0x2300 — needs to be in all fonts.)
 */
void decodeTextSymbols(QString &text) {
  text.replace(QLatin1StringView("%%c"), QStringLiteral("⌀"),
               Qt::CaseInsensitive);
  text.replace(QLatin1StringView("%%d"), QStringLiteral("°"),
               Qt::CaseInsensitive);
  text.replace(QLatin1StringView("%%p"), QStringLiteral("±"),
               Qt::CaseInsensitive);
}
} // namespace

QString RS_FilterDXFRW::toDxfString(const QString &str, const bool caretCodes) {
  return dxfEncodedString(str, caretCodes, true);
}

QString RS_FilterDXFRW::toDxfSingleLineString(const QString &str,
                                              const bool caretCodes) {
  return dxfEncodedString(str, caretCodes, false);
}

/**
 * Converts a DXF encoded string into a native Unicode string.
 *
 * The groups "{...}" and the formatting commands of MTEXT stay in the text:
 * RS_MText ends the commands of a group with it, and the next save keeps them.
 */
QString RS_FilterDXFRW::toNativeString(const QString &data) {
  // Run BEFORE the \P/\~ pass so ^J (LF), ^M (CR), ^I (TAB) decode first;
  // also subsumes the prior hard-coded "^I → 4 spaces" rule with the general
  // formula (^I → TAB).
  QString res = decodeCaretCodes(data);

  // Replace literal escape sequences. Each replace() mutates in place;
  // the prior `res = res.replace(...)` was an unnecessary self-assignment.
  res.replace(QLatin1StringView("\\P"), QLatin1StringView("\n")); // line feed
  res.replace(QLatin1StringView("\\~"), QLatin1StringView(" "));  // space
  decodeTextSymbols(res);

  return res;
}

QString RS_FilterDXFRW::toNativeSingleLineString(const QString &data) {
  QString res = decodeCaretCodes(data);
  decodeTextSymbols(res);
  return res;
}

/**
 * Converts the given number from a DXF file into an AngleFormat enum.
 *
 * @param num $DIMAUNIT from DXF (0: decimal deg, 1: deg/min/sec, 2: gradians,
 *                                3: radians, 4: surveyor's units)
 *
 * @ret Matching AngleFormat enum value.
 */
RS2::AngleFormat RS_FilterDXFRW::numberToAngleFormat(int num) {
  switch (num) {
  default:
  case 0:
    return RS2::DegreesDecimal;
  case 1:
    return RS2::DegreesMinutesSeconds;
  case 2:
    return RS2::Gradians;
  case 3:
    return RS2::Radians;
  case 4:
    return RS2::Surveyors;
  }
}

/**
 * Converts AngleFormat enum to DXF number.
 */
int RS_FilterDXFRW::angleFormatToNumber(RS2::AngleFormat af) {
  switch (af) {
  default:
  case RS2::DegreesDecimal:
    return 0;
  case RS2::DegreesMinutesSeconds:
    return 1;
  case RS2::Gradians:
    return 2;
  case RS2::Radians:
    return 3;
  case RS2::Surveyors:
    return 4;
  }
}

/**
 * converts a DXF unit setting (e.g. INSUNITS) to a unit enum.
 */
RS2::Unit RS_FilterDXFRW::numberToUnit(int num) {
  switch (num) {
  default:
  case 0:
    return RS2::None;
  case 1:
    return RS2::Inch;
  case 2:
    return RS2::Foot;
  case 3:
    return RS2::Mile;
  case 4:
    return RS2::Millimeter;
  case 5:
    return RS2::Centimeter;
  case 6:
    return RS2::Meter;
  case 7:
    return RS2::Kilometer;
  case 8:
    return RS2::Microinch;
  case 9:
    return RS2::Mil;
  case 10:
    return RS2::Yard;
  case 11:
    return RS2::Angstrom;
  case 12:
    return RS2::Nanometer;
  case 13:
    return RS2::Micron;
  case 14:
    return RS2::Decimeter;
  case 15:
    return RS2::Decameter;
  case 16:
    return RS2::Hectometer;
  case 17:
    return RS2::Gigameter;
  case 18:
    return RS2::Astro;
  case 19:
    return RS2::Lightyear;
  case 20:
    return RS2::Parsec;
  }
  return RS2::None;
}

/**
 * Converts a unit enum into a DXF unit number e.g. for INSUNITS.
 */
int RS_FilterDXFRW::unitToNumber(RS2::Unit unit) {
  switch (unit) {
  default:
  case RS2::None:
    return 0;
  case RS2::Inch:
    return 1;
  case RS2::Foot:
    return 2;
  case RS2::Mile:
    return 3;
  case RS2::Millimeter:
    return 4;
  case RS2::Centimeter:
    return 5;
  case RS2::Meter:
    return 6;
  case RS2::Kilometer:
    return 7;
  case RS2::Microinch:
    return 8;
  case RS2::Mil:
    return 9;
  case RS2::Yard:
    return 10;
  case RS2::Angstrom:
    return 11;
  case RS2::Nanometer:
    return 12;
  case RS2::Micron:
    return 13;
  case RS2::Decimeter:
    return 14;
  case RS2::Decameter:
    return 15;
  case RS2::Hectometer:
    return 16;
  case RS2::Gigameter:
    return 17;
  case RS2::Astro:
    return 18;
  case RS2::Lightyear:
    return 19;
  case RS2::Parsec:
    return 20;
  }
  return 0;
}

/**
 * Checks if the given variable is two-dimensional (e.g. $LIMMIN).
 */
bool RS_FilterDXFRW::isVariableTwoDimensional(const QString &var) {
  if (var == "$LIMMIN" || var == "$LIMMAX" || var == "$PLIMMIN" ||
      var == "$PLIMMAX" || var == "$GRIDUNIT" || var == "$VIEWCTR") {
    return true;
  } else {
    return false;
  }
}

void RS_FilterDXFRW::addPolylineSegment(
    RS_Polyline &polyline, const RS_Vector &prev_pos, const RS_Vector &curr_pos,
    const double segmentBulge, const double nextBulge,
    const std::vector<std::shared_ptr<DRW_Variant>> &extData) {
  bool isLcData = false;
  double yRadius = 0.0;

  // Issue #1946: LibreCAD may use elliptic arcs internally, but dxf file saving
  // uses arcs only. Minor radius of elliptic is saved as DRW_Variant::content
  // The content is flagged as "LibreCAD"
  for (const std::shared_ptr<DRW_Variant> &var : extData) {
    if (var == nullptr)
      continue;
    if (var->code() == 1001) {
      std::string marker;
      isLcData = readXDataMarker(var.get(), marker) == XDataReadResult::Valid &&
                 marker == "LibreCad";
    } else if (isLcData && var->code() == 1040) {
      double radius = 0.0;
      if (readXDataDouble(var.get(), 1040, radius) == XDataReadResult::Valid) {
        yRadius = radius;
      } else {
        isLcData = false;
      }
    }
  }
  bool isElliptic = yRadius > RS_TOLERANCE;

  if (isElliptic) {
    std::unique_ptr<RS_Arc> arc{
        RS_Polyline::arcFromBulge(prev_pos, curr_pos, segmentBulge)};
    if (arc != nullptr && arc->getRadius() >= RS_TOLERANCE) {
      double radius = arc->getRadius();
      double scaleRatio = yRadius / radius;
      RS_Ellipse *ellipse =
          RS_Polyline::convertToEllipse(std::make_pair(arc.get(), scaleRatio));
      if (ellipse != nullptr) {
        ellipse->setParent(&polyline);
        // ellipse->setSelected(polyline.isSelected());
        ellipse->setPen(RS_Pen(RS2::FlagInvalid));
        ellipse->setLayer(nullptr);
        polyline.addEntity(ellipse);
        polyline.getData().endpoint = curr_pos;
        polyline.setNextBulge(nextBulge);
        return;
      }
    }
  }

  // A malformed LibreCAD elliptic sidecar must not leave a gap in an
  // otherwise valid polyline. addVertex consumes the current outgoing bulge
  // and stores the following vertex's bulge for the next segment.
  polyline.addVertex(curr_pos, nextBulge, false);
}

#ifdef DWGSUPPORT
QString RS_FilterDXFRW::printDwgVersion(int v) {
  switch (v) {
  case DRW::MC00:
    return "MC0.0/R1.1";
  case DRW::AC12:
    return "AC1.2/R1.2";
  case DRW::AC14:
    return "AC1.4/R1.4";
  case DRW::AC150:
    return "AC1.50/R2.0";
  case DRW::AC210:
    return "AC2.10/R2.10";
  case DRW::AC1002:
    return "AC1002/R2.5";
  case DRW::AC1003:
    return "AC1003/R2.6";
  case DRW::AC1004:
    return "AC1004/R9";
  case DRW::AC1006:
    return "AC1006/R10";
  case DRW::AC1009:
    return "AC1009/R11-R12";
  case DRW::AC1012:
    return "AC1012/R13";
  case DRW::AC1014:
    return "AC1014/R14";
  case DRW::AC1015:
    return "AC1015/R2000";
  case DRW::AC1018:
    return "AC1018/R2004";
  case DRW::AC1021:
    return "AC1021/R2007";
  case DRW::AC1024:
    return "AC1024/R2010";
  case DRW::AC1027:
    return "AC1027/R2013";
  case DRW::AC1032:
    return "AC1032/R2018";
  default:
    return "unknown";
  }
}

bool RS_FilterDXFRW::sameRawObjectEncodingFamily(DRW::Version src,
                                                 DRW::Version tgt) {
  // STRICT source==target only. The earlier "encoding family" widening (Alt-A)
  // grouped {AC1015,AC1018} and {AC1024,AC1027,AC1032} as cross-version
  // replayable, but a deep review proved the raw OBJECT/ENTITY bytes are NOT
  // safely replayable across a version boundary: the common object/entity
  // header layout differs (AC1015 lacks the R2004 xDictFlag bit and carries
  // entity prev/next link handles AC1018 drops; AC1024 lacks the has_ds_data
  // bit AC1027/AC1032 add), and even where common headers match the per-version
  // object BODY encoding can differ -- the raw bytes were written FOR the
  // source version. Replaying them into another version's frame (with a fresh
  // valid CRC) yields silently-malformed output. So raw replay is allowed only
  // when the target version equals the source version; a cross-version save
  // cleanly drops the raw-preserved metadata instead of corrupting it.
  return src == tgt;
}

void RS_FilterDXFRW::printDwgError(int le) {
  switch (le) {
  case DRW::BAD_UNKNOWN:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("unknown error opening dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_UNKNOWN");
    break;
  case DRW::BAD_OPEN:
    RS_DIALOGFACTORY->commandMessage(QObject::tr("can't open this dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_OPEN");
    break;
  case DRW::BAD_VERSION:
    if (m_dwgVersion != DRW::UNKNOWNV) {
      const QString actual = dwgVersionDisplay(m_dwgVersion);
      RS_DIALOGFACTORY->commandMessage(
          QObject::tr(
              "Cannot open DWG: file is %1; LibreCAD supports %2 and "
              "newer. "
              "Convert with GNU LibreDWG (dwgread / dwg2dxf) or re-save "
              "from a recent CAD tool.")
              .arg(actual)
              .arg(dwgVersionDisplay(DRW::AC1012)));
      RS_DEBUG->print("RS_FilterDXFRW::printDwgError: BAD_VERSION (%s)",
                      actual.toUtf8().constData());
    } else {
      RS_DIALOGFACTORY->commandMessage(QObject::tr("unsupported dwg version"));
      RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_VERSION");
    }
    break;
  case DRW::BAD_READ_METADATA:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("error reading file metadata in dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_READ_FILE_HEADER");
    break;
  case DRW::BAD_READ_FILE_HEADER:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("error reading file header in dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_READ_FILE_HEADER");
    break;
  case DRW::BAD_READ_HEADER:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("error reading header vars in dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_READ_HEADER");
    break;
  case DRW::BAD_READ_CLASSES:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("error reading classes in dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_READ_CLASSES");
    break;
  case DRW::BAD_READ_HANDLES:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("error reading offsets in dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_READ_OFFSETS");
    break;
  case DRW::BAD_READ_TABLES:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("error reading tables in dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_READ_TABLES");
    break;
  case DRW::BAD_READ_BLOCKS:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("error reading blocks in dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_READ_OFFSETS");
    break;
  case DRW::BAD_READ_ENTITIES:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("error reading entities in dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_READ_ENTITIES");
    break;
  case DRW::BAD_READ_OBJECTS:
    RS_DIALOGFACTORY->commandMessage(
        QObject::tr("error reading objects in dwg file"));
    RS_DEBUG->print("RS_FilterDXFRW::printDwgError: DRW::BAD_READ_OBJECTS");
    break;
  default:
    break;
  }
}

QString RS_FilterDXFRW::strVal(const DRW_Variant *var) {
  if (var == nullptr || var->type() != DRW_Variant::STRING ||
      var->content.s == nullptr)
    return {};
  return QString::fromUtf8(var->content.s->c_str());
}

#endif // DWGSUPPORT
