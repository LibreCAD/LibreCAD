/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License version 2 as published by the Free Software 
** Foundation and appearing in the file gpl-2.0.txt included in the
** packaging of this file.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
** 
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** This copyright notice MUST APPEAR in all copies of the script!  
**
**********************************************************************/

#ifndef QG_LINETYPEBOX_H
#define QG_LINETYPEBOX_H

#include <QComboBox>

#include <optional>
#include <vector>

#include "lc_linetype.h"
#include "rs.h"
#include "rs_pen.h"

class LC_LineTypeList;

/**
 * A combobox for choosing a line type.
 */
class QG_LineTypeBox : public QComboBox {
    Q_OBJECT
public:
    /// The picture and the text a combo given this list shows for a pen's
    /// line type where the drawing decides them, for a host that draws the
    /// value without a combo. A null icon or an empty text means the stock
    /// picture or text of the pen's enum, which the host already has.
    struct RowLook {
        QIcon icon;
        QString text;
    };

    explicit QG_LineTypeBox(QWidget* parent = nullptr);
    QG_LineTypeBox(bool showByLayer, bool showUnchanged, QWidget* parent = nullptr, const char* name = nullptr);
    ~QG_LineTypeBox() override;

    RS2::LineType getLineType() const {
        return m_currentLineType;
    }

    void setLineType(RS2::LineType t);
    void setLayerLineType(RS2::LineType t);

    void init(bool showByLayer, bool showUnchanged, bool showNoPen = false);
    /// Rows for a drawing: the built-in rows, then the line types its table adds.
    /// A null list gives the built-in combo.
    void init(const LC_LineTypeList* list, bool showByLayer, bool showUnchanged, bool showNoPen = false);
    /// Refills the rows for another drawing (null: built-ins only), keeps the
    /// selection, emits nothing.
    void rebuild(const LC_LineTypeList* list);
    /// Selects the row of a pen's line type; a name without a row gets a
    /// temporary one.
    void setLineTypeOf(const RS_Pen& pen);
    /// Writes the selected row's line type into a pen.
    void applyLineTypeTo(RS_Pen& pen) const;
    /// How the drawing defines the line type a pen names: the name as the
    /// drawing spells it, its description and its dashes. Empty for a pen
    /// without a name, a plain built-in and a name the drawing does not define.
    std::optional<LC_LineType> definitionOf(const RS_Pen& pen) const;
    /// Paints the By Layer row with the picture of the row this layer pen selects.
    void setLayerLineTypeOf(const RS_Pen& layerPen);
    /// The picture and the text of the row a combo given this list shows for a
    /// pen's line type, where the drawing decides them.
    static RowLook rowLookOf(const LC_LineTypeList* list, const RS_Pen& pen,
                             const QPalette& palette, qreal devicePixelRatio, const QFont& font);
    /// The icon size of a combo that has a drawing's list.
    static QSize listIconSize();
    /// The icon size of a full-size sample, shared with the line type lists.
    static QSize sampleIconSize();
    /// The pixels per drawing unit of the full-size sample: a unit of
    /// RS2::None counts as millimeters.
    static double samplePixelsPerUnit(RS2::Unit unit);
    /// A picture of a dash list at pixelsPerUnit pixels per drawing unit across
    /// the whole width. A long period is fitted when the minimum widths for
    /// visible dots and gaps allow it; otherwise the start of the pattern shows.
    static QIcon patternIcon(const std::vector<double>& pattern, double pixelsPerUnit,
                             const QSize& logicalSize, qreal devicePixelRatio,
                             const QPalette& palette);
    /// A line type the drawing defines: a spelling of its own, or a built-in it
    /// redefines.
    static bool isDrawingEntry(const LC_LineType& entry);

    bool isUnchanged() const {
        return m_unchanged;
    }

protected:
    void changeEvent(QEvent* event) override;

private
    slots :
    void slotLineTypeChanged(int index);
    signals :
    void lineTypeChanged(RS2::LineType);

private:
    /// Per-row data: the enum, the spelling the row writes, and the row kind.
    enum ItemRole {
        LineTypeRole = Qt::UserRole,
        LineTypeNameRole = Qt::UserRole + 1,
        LineTypeRowKindRole = Qt::UserRole + 2,
        LineTypeDescriptionRole = Qt::UserRole + 3,
        LineTypePatternRole = Qt::UserRole + 4,
    };
    /// The kinds start at 1: a row without one (the separator) reads as 0.
    enum RowKind {
        SpecialRow = 1,
        BuiltInRow,
        TableRow,
        TemporaryRow,
    };

    void fillRows(const LC_LineTypeList* list);
    void addBuiltInRows(const LC_LineTypeList* list);
    void setRowEntry(int index, const LC_LineType& entry);
    std::vector<double> rowPattern(int index) const;
    void applyRowIcons();
    QIcon modeIcon(const std::vector<double>* pattern) const;
    QIcon previewIcon(const std::vector<double>& pattern) const;
    QIcon missingIcon() const;
    void paintLayerRow(const RS_Pen& layerPen);
    void readRow(int index);
    int indexForName(const QString& name) const;
    int indexForEnum(RS2::LineType type) const;
    int indexForRowOfName(const QString& name, RS2::LineType type) const;
    bool isCanonicalName(const QString& name, RS2::LineType type) const;
    void removeTemporaryRow();
    int appendTemporaryRow(const QString& name, RS2::LineType type);

    RS2::LineType m_currentLineType = RS2::SolidLine;
    bool m_showByLayer = false;
    bool m_showUnchanged = false;
    bool m_showNoPen = false;
    bool m_unchanged = false;
    bool m_hasList = false;
    bool m_initialized = false;
    bool m_hasSeparator = false;
    RS_Pen m_sourcePen;
    bool m_hasSource = false;
    int m_sourceRowIndex = -1;
    int m_builtInStart = 0;
    /// Whether the 40x14 size belongs to list mode; leaving it hands the icon
    /// size back to the style.
    bool m_listIconSize = false;
    /// The layer pen whose picture the By Layer row copies; a rebuild forgets
    /// it, because the host paints the row again.
    std::optional<RS_Pen> m_layerPen;
};

#endif
