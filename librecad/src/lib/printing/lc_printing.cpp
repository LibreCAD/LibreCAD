/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2024 LibreCAD.org
** Copyright (C) 2024 Dongxu Li (dongxuli2011@gmail.com)

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
**********************************************************************/

#include "lc_printing.h"

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPrintDialog>
#include <QPrinter>
#include <QRegularExpression>
#include <algorithm>

#include "lc_graphicviewport.h"
#include "lc_printpreviewview.h"
#include "lc_printviewportrenderer.h"
#include "qc_mdiwindow.h"
#include "qg_graphicview.h"
#include "rs_debug.h"
#include "rs_painter.h"
#include "rs_settings.h"
#include "rs_units.h"

// fixme - sand - files - this class should not be in /lib, it has outer dependencies. Review it!!!!
namespace {
    // supported paper formats should be added here
    const std::map<RS2::PaperFormat, QPageSize::PageSizeId> PAPER_TO_PAGE = {
        {
            {RS2::A0, QPageSize::A0},
            {RS2::A1, QPageSize::A1},
            {RS2::A2, QPageSize::A2},
            {RS2::A3, QPageSize::A3},
            {RS2::A4, QPageSize::A4},

            /* Removed ISO "B" and "C" series,  C5E,  Comm10E,  DLE,  (envelope sizes) */

            {RS2::Letter, QPageSize::Letter},
            {RS2::Legal, QPageSize::Legal},
            {RS2::Tabloid, QPageSize::Tabloid},

            //case RS2::Ansi_A, QPageSize::AnsiA},
            //case RS2::Ansi_B, QPageSize::AnsiB},
            {RS2::Ansi_C, QPageSize::AnsiC},
            {RS2::Ansi_D, QPageSize::AnsiD},
            {RS2::Ansi_E, QPageSize::AnsiE},
            {RS2::Arch_A, QPageSize::ArchA},
            {RS2::Arch_B, QPageSize::ArchB},
            {RS2::Arch_C, QPageSize::ArchC},
            {RS2::Arch_D, QPageSize::ArchD},
            {RS2::Arch_E, QPageSize::ArchE},
        }
    };

    /**
     * @brief setFileNameColor - get the printing output file name and black/white or color mode
     * @returns QString - the PDF file name to export to
     * @param printer - a QPrinter
     * @param graphic - the graphic to print
     */
    QString setFileNameColor(QPrinter& printer, const RS_Graphic& graphic) {
        QString pdfFileName = graphic.getFilename();
        if (pdfFileName.isEmpty()) {
            pdfFileName = graphic.getAutoSaveFileName();
        }
        static QRegularExpression reSuffix{R"(\.dxf$)", QRegularExpression::CaseInsensitiveOption};
        pdfFileName.replace(reSuffix, ".pdf");

        // color or black/white mode
        LC_GROUP_GUARD("Print");
        printer.setColorMode(static_cast<QPrinter::ColorMode>(LC_GET_INT("ColorMode", QPrinter::Color)));
        return pdfFileName;
    }
}

QPageSize::PageSizeId LC_Printing::rsToQtPaperFormat(const RS2::PaperFormat paperFormat) {
    return (PAPER_TO_PAGE.count(paperFormat) == 1) ? PAPER_TO_PAGE.at(paperFormat) : QPageSize::Custom;
}

void LC_Printing::setupPageLayout(QPrinter& printer, bool landscape, QPageSize::PageSizeId paperSizeName,
                                  const RS_Vector& paperSize, RS2::Unit unit, const QMarginsF& paperMargins)
{
    QPageLayout layout;
    layout.setMode(QPageLayout::FullPageMode);
    layout.setUnits(QPageLayout::Millimeter);

    if (paperSizeName == QPageSize::Custom) {
        RS_Vector s = RS_Units::convert(paperSize, unit, RS2::Millimeter);
        if (landscape)
            s = s.flipXY();
        layout.setPageSize(QPageSize{QSizeF(s.x, s.y), QPageSize::Millimeter}, paperMargins);
    } else {
        layout.setPageSize(QPageSize{paperSizeName}, paperMargins);
    }
    layout.setOrientation(landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    printer.setPageLayout(layout);
}

bool LC_Printing::printGraphic(QPrinter& printer, RS_Graphic& graphic, const RS2::DrawingMode drawingMode,
                               const bool scaleLineWidth) {
    // The printer opens the output file, or starts the print job, when painting begins
    RS_Painter painter(&printer);
    if (!painter.isActive()) {
        return false;
    }

    QMarginsF margins = printer.pageLayout().margins(QPageLayout::Millimeter);
    //        LC_ERR << "Printer margins (mm): " << margins.left()<<": "<<margins.top()<<" : "<<margins.right()<<" : "<<margins.bottom();

    double printerWidth = printer.width();
    double printerHeight = printer.height();

    double printerFx = printerWidth / printer.widthMM();
    double printerFy = printerHeight / printer.heightMM();

    painter.setClipRect(margins.left() * printerFx, margins.top() * printerFy,
                        printerWidth - (margins.left() + margins.right()) * printerFx,
                        printerHeight - (margins.top() + margins.bottom()) * printerFy);

    LC_GraphicViewport viewport;
    viewport.setDocument(&graphic);
    viewport.setBorders(0, 0, 0, 0);
    viewport.setSize(printerWidth, printerHeight);

    LC_PrintViewportRenderer renderer(&viewport, &painter);
    viewport.loadSettings();
    renderer.loadSettings();

    renderer.setDrawingMode(drawingMode);
    renderer.setLineWidthScaling(scaleLineWidth);

    RS2::Unit unit = graphic.getUnit();
    double fx = printerFx * RS_Units::getFactorToMM(unit);
    double fy = printerFy * RS_Units::getFactorToMM(unit);
    //RS_DEBUG->print(RS_Debug::D_ERROR, "paper size=(%d, %d)\n",
    //                printer.widthMM(),printer.heightMM());

    double f = (fx + fy) / 2.0;

    LC_PlotSettings* ps = graphic.getPlotSettings();
    double scale = ps->getPaperScale();
    renderer.setPaperScale(scale);
    double factor = f * scale;

    //RS_DEBUG->print(RS_Debug::D_ERROR, "PaperSize=(%d, %d)\n",printer.widthMM(), printer.heightMM());

    double baseX = graphic.getPaperInsertionBase().x;
    double baseY = graphic.getPaperInsertionBase().y;

    int numX = ps->getPagesNumHoriz();
    int numY = ps->getPagesNumVert();
    RS_Vector printArea = ps->getPrintAreaSize(false);

    for (int pY = 0; pY < numY; pY++) {
        double offsetY = printArea.y * pY;
        for (int pX = 0; pX < numX; pX++) {
            double offsetX = printArea.x * pX;
            // First page is created automatically.
            // Extra pages must be created manually.
            if (pX > 0 || pY > 0) {
                printer.newPage();
            }

            viewport.justSetOffsetAndFactor(static_cast<int>((baseX - offsetX) * f), static_cast<int>((baseY - offsetY) * f), factor);

            painter.setViewPort(&viewport); // update offset
            renderer.render();

            //                painter.setDrawSelectedOnly(true);
            //                gv.drawEntity(&painter, graphic);
            //                painter.setDrawSelectedOnly(false);
            //                gv.drawEntity(&painter, graphic);
        }
    }

    // Calling QPainter::end() is automatic at QPainter destructor
    return true;
}

void LC_Printing::print(QC_MDIWindow &mdiWindow, PrinterType printerType) {
    RS_Graphic* graphic = mdiWindow.getDocument()->getGraphic();

    if (graphic == nullptr) {
        RS_DEBUG->print(RS_Debug::D_WARNING, "QC_ApplicationWindow::slotFilePrint: " "no graphic");
        return;
    }

    QPrinter printer(QPrinter::HighResolution);
    if (printerType == PrinterType::PDF) {
        // Issue #3187: PDF before the page. A system printer refuses a page size it
        // does not have, and a PDF started from it keeps the printer's page.
        printer.setOutputFormat(QPrinter::PdfFormat);
    }
    // fullPage must be set to true to get full width and height
    // (without counting margins).
    printer.setFullPage(true);

    bool landscape = false;
    LC_PlotSettings* ps = graphic->getPlotSettings();
    RS2::PaperFormat paperFormat = ps->getPaperFormat(&landscape);
    QPageSize::PageSizeId paperSizeName = rsToQtPaperFormat(paperFormat);
    RS_Vector paperSize = ps->getPaperSize();
    RS2::Unit unit = graphic->getUnit();
    const auto printMargins = graphic->activeLayoutMargins();
    QMarginsF paperMargins{printMargins[0],   // left
                           printMargins[1],   // top
                           printMargins[2],   // right
                           printMargins[3]};  // bottom

    // Issue #2337: use QPageLayout to set page size, orientation, and margins
    // together. On Linux/CUPS, setting orientation via setPageOrientation()
    // after setPageSize() with a standard size ID may not propagate correctly,
    // resulting in portrait-only output regardless of the landscape setting.
    LC_Printing::setupPageLayout(printer, landscape, paperSizeName, paperSize, unit, paperMargins);

    // Issue #2130: populate the output file name for
    QString defaultFile = setFileNameColor(printer, *graphic);

    // printer setup:
    bool bStartPrinting = false;
    if (printerType == PrinterType::PDF) {
        printer.setResolution(1200);
        // Issue #1897, exporting PDF margins to to follow the drawing settings
        QPageLayout pdfLayout = printer.pageLayout();
        pdfLayout.setMinimumMargins({});
        printer.setPageLayout(pdfLayout);
        const QString pdfFile = QFileDialog::getSaveFileName(
            &mdiWindow,
            QObject::tr("Export to PDF"),
            defaultFile,
            QObject::tr("PDF files (*.pdf);;All files (*.*)"));
        // An empty name means the dialog was cancelled
        if (pdfFile.isEmpty())
            return;
        printer.setOutputFileName(pdfFile);
        bStartPrinting = true;
    }
    else {
        printer.setOutputFileName(""); // uncheck 'Print to file' checkbox
        printer.setOutputFormat(QPrinter::NativeFormat);

        QPrintDialog printDialog(&printer, &mdiWindow);
        printDialog.setOption(QAbstractPrintDialog::PrintToFile);
        printDialog.setOption(QAbstractPrintDialog::PrintShowPageSize);
        bStartPrinting = (QDialog::Accepted == printDialog.exec());

        auto equalPaperSize = [&printer](const RS_Vector &v0, const RS_Vector &v1) {
            // from DPI to pixel/mm
            auto resolution = RS_Units::convert(1., RS2::Millimeter, RS2::Inch) * printer.resolution();
            // ignore difference within two pixels
            return v0.distanceTo(v1) * resolution <= 2.;
        };
        auto equalMargins = [&printer](const QMarginsF &drawingMargins) {
            QMarginsF printerMarginsPixels = printer.pageLayout().marginsPixels(printer.resolution());
            // from DPI to pixel/mm
            auto resolution = RS_Units::convert(1., RS2::Millimeter, RS2::Inch) * printer.resolution();
            // assuming drawingMargins in mm
            QMarginsF drawingMarginsPixels = drawingMargins * resolution;
            QMarginsF diff = printerMarginsPixels - drawingMarginsPixels;
            // ignore difference within two pixels
            return std::max({std::abs(diff.left()), std::abs(diff.right()), std::abs(diff.top()), std::abs(diff.bottom())}) <= 2.;
        };

        RS_Vector paperSizeMm = RS_Units::convert(paperSize, unit, RS2::Millimeter);

        QRectF paperRect = printer.paperRect(QPrinter::Millimeter);
        RS_Vector printerSizeMm{paperRect.width(), paperRect.height()};
        if (bStartPrinting && (!equalPaperSize(printerSizeMm, paperSizeMm) || !equalMargins(paperMargins))) {
            QMarginsF printerMargins = printer.pageLayout().margins(QPageLayout::Millimeter);
            QMessageBox msgBox(&mdiWindow);
            msgBox.setWindowTitle(QObject::tr("Paper settings"));
            msgBox.setText(QObject::tr("Paper size and/or margins have been changed!"));
            msgBox.setInformativeText(QObject::tr("Do you want to apply changes to current drawing?"));
            msgBox.setStandardButtons(QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
            msgBox.setDefaultButton(QMessageBox::Cancel);
            qreal printMarginsLeft = printerMargins.left();
            qreal printMarginsTop = printerMargins.top();
            qreal printMarginsRight = printerMargins.right();
            qreal printMarginsBottom = printerMargins.bottom();
            QString detailedText =
                QObject::tr(
                    "Drawing settings:\n" "\tsize: %1 x %2 (%3)\n" "\tmargins: %4, %5, %6, %7\n" "\n" "Printer settings:\n"
                    "\tsize: %8 x %9 (%10)\n" "\tmargins: %11, %12, %13, %14\n").arg(paperSize.x).arg(paperSize.y).
                                                                                 arg(RS_Units::paperFormatToString(paperFormat)).
                                                                                 arg(RS_Units::convert(
                                                                                     paperMargins.left(), RS2::Millimeter,
                                                                                     unit)).
                                                                                 arg(RS_Units::convert(
                                                                                     paperMargins.top(), RS2::Millimeter,
                                                                                     unit)).
                                                                                 arg(RS_Units::convert(
                                                                                     paperMargins.right(), RS2::Millimeter,
                                                                                     unit)).arg(RS_Units::convert(
                                                                                     paperMargins.bottom(), RS2::Millimeter,
                                                                                     unit)).arg(RS_Units::convert(
                                                                                     printerSizeMm.x, RS2::Millimeter,
                                                                                     unit)).arg(RS_Units::convert(
                                                                                     printerSizeMm.y, RS2::Millimeter,
                                                                                     unit)).arg(printer.pageLayout().pageSize().name()).
                                                                                 arg(RS_Units::convert(
                                                                                     printMarginsLeft, RS2::Millimeter,
                                                                                     unit)).arg(RS_Units::convert(
                                                                                     printMarginsTop, RS2::Millimeter, unit)).arg(
                                                                                     RS_Units::convert(
                                                                                         printMarginsRight, RS2::Millimeter, unit)).arg(
                                                                                     RS_Units::convert(
                                                                                         printMarginsBottom, RS2::Millimeter, unit));
            msgBox.setDetailedText(detailedText);
            int answer = msgBox.exec();
            switch (answer) {
                case QMessageBox::Yes:
                    ps->setPaperSize(RS_Units::convert(printerSizeMm, RS2::Millimeter, unit));
                    graphic->setActiveLayoutMargins(printMarginsLeft, printMarginsTop, printMarginsRight, printMarginsBottom);
                    break;
                case QMessageBox::No:
                    break;
                case QMessageBox::Cancel:
                default:
                    bStartPrinting = false;
                    break;
            }
        }
    }

    if (!bStartPrinting)
        return;

    RS_DEBUG->print(RS_Debug::D_INFORMATIONAL, "QC_ApplicationWindow::slotFilePrint: resolution is %d", printer.resolution());

    // fixme - sand rework this later - it seems that printing in general should be refined.
    QG_GraphicView* graphicView = mdiWindow.getGraphicView();
    RS2::DrawingMode drawingMode = RS2::DrawingMode::ModeAuto;
    if (graphicView->isPrintPreview()) {
        auto printPreview = dynamic_cast<LC_PrintPreviewView*>(graphicView);
        if (printPreview != nullptr) {
            drawingMode = printPreview->getDrawingMode();
        }
    }

    QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));
    const bool printed = printGraphic(printer, *graphic, drawingMode, graphicView->getLineWidthScaling());
    QApplication::restoreOverrideCursor();

    {
        LC_GROUP_GUARD("Print");
        LC_SET("ColorMode", printer.colorMode());
        LC_SET("FileName", printer.outputFileName());
    }

    if (!printed) {
        // The output file could not be opened, or the print job could not start
        const QString message = printer.outputFileName().isEmpty()
            ? QObject::tr("Cannot start printing on %1.").arg(printer.printerName())
            : QObject::tr("Cannot write the file\n%1\nPlease check the filename and permissions.")
                  .arg(QDir::toNativeSeparators(printer.outputFileName()));
        QMessageBox::critical(&mdiWindow,
                              printerType == PrinterType::PDF ? QObject::tr("Export to PDF") : QObject::tr("Print"),
                              message);
    }
}
