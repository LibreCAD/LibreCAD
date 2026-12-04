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
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301 USA
**
** This copyright notice MUST APPEAR in all copies of the script!
**
**********************************************************************/

#ifndef RS_MTEXT_H
#define RS_MTEXT_H

#include <cstddef>
#include <memory>

#include <vector>

#include "rs_entitycontainer.h"
#include "lc_textentitystate.h"

class RS_Text;
class RS_Font;

/**
 * Holds the data that defines a text entity.
 */
struct RS_MTextData {
    /**
     * Vertical alignments.
     */
    enum VAlign {
        VATop, /**< Top. */
        VAMiddle, /**< Middle */
        VABottom /**< Bottom */
    };

    /**
     * Horizontal alignments.
     */
    enum HAlign {
        HALeft, /**< Left */
        HACenter, /**< Centered */
        HARight /**< Right */
    };

    /**
     * MText drawing direction.
     */
    enum MTextDrawingDirection {
        LeftToRight, /**< Left to right */
        RightToLeft, /**< Right to left*/
        TopToBottom, /**< Top to bottom */
        ByStyle /**< Inherited from associated text style */
    };

    /**
     * Line spacing style for MTexts.
     */
    enum MTextLineSpacingStyle {
        AtLeast, /**< Taller characters will override */
        Exact /**< Taller characters will not override */
    };

    /**
     * Default constructor. Leaves the data object uninitialized.
     */
    RS_MTextData() = default;

    /**
     * Constructor with initialisation.
     *
     * @param insertionPoint Insertion point
     * @param height Nominal (initial) text height
     * @param width Reference rectangle width
     * @param valign Vertical alignment
     * @param halign Horizontal alignment
     * @param drawingDirection Drawing direction
     * @param lineSpacingStyle Line spacing style
     * @param lineSpacingFactor Line spacing factor
     * @param text Text string
     * @param style Text style name
     * @param angle Rotation angle
     * @param updateMode RS2::Update will update the text entity instantly
     *    RS2::NoUpdate will not update the entity. You can update
     *    it later manually using the update() method. This is
     *    often the case since you might want to adjust attributes
     *    after creating a text entity.
     */
    RS_MTextData(const RS_Vector& insertionPoint, double height, double width, VAlign valign, HAlign halign,
                 MTextDrawingDirection drawingDirection, MTextLineSpacingStyle lineSpacingStyle, double lineSpacingFactor,
                 const QString& text, const QString& style, double angle, RS2::UpdateMode updateMode = RS2::Update);

    /** Insertion point */
    RS_Vector insertionPoint;
    /** Nominal (initial) text height */
    double height = 0.;
    /** Reference rectangle width */
    double width = 0.;
    /** Vertical alignment */
    VAlign valign = VATop;
    /** Horizontal alignment */
    HAlign halign = HALeft;
    /** Drawing direction */
    MTextDrawingDirection drawingDirection = LeftToRight;
    // Imported LibreCad RTL marker 1 retains the historical reversal layout.
    bool legacyRtlLayout = false;
    /** Line spacing style */
    MTextLineSpacingStyle lineSpacingStyle = AtLeast;
    /** Line spacing factor */
    double lineSpacingFactor = 1.;
    /** Text string */
    QString text;
    /** Canonical source and explicit profile edit authority; never shaped text. */
    LC_TextEntityState textState;
    /** Text style name */
    QString style;
    /** Rotation angle */
    double angle = 0.;
    /** Update mode */
    RS2::UpdateMode updateMode = RS2::NoUpdate;// fixme - sand - review this flag. It seems it's just a helper, so it's not consistent with other entities
};

std::ostream& operator<<(std::ostream& os, const RS_MTextData& td);

/**
 * Class for a text entity.
 * Please note that text strings can contain special
 * characters such as %%c for a diameter sign as well as unicode
 * characters. Line feeds are stored as real line feeds in the string.
 *
 * @author Andrew Mustun
 */
class RS_MText : public RS_EntityContainer {
public:
    RS_MText(RS_EntityContainer* parent, const RS_MTextData& d);
    RS_MText(const RS_MText& other);
    ~RS_MText() override = default;

    RS_Entity* clone() const override;

    /** Clone a retained display and snapshot its explicitly sourced glyph blocks.
     *  Returns null for borrowed, unsupported or over-budget trees. This does
     *  not stage transforms or transfer drawing layers and styles. The root
     *  is detached; explicit layers and unresolved resource/ownership handles
     *  anywhere in the retained tree are refused. Deleted or cyclic source
     *  ancestors are refused; source ancestors and font lists must stay alive
     *  for the duration of the call.
     *  Raw pen fields are retained, but appearance inherited from the original
     *  root's parent (including pen and layer) is not. The caller must resolve
     *  or transfer those attributes and styles before relying on that appearance.
     */
    struct RetainedGlyphBudget {
        std::size_t nodes = 65536;
        std::size_t textUnits = 1048576;
        std::size_t previewBytes = 8 * 1024 * 1024;
        std::size_t lookupWork = 16 * 1024 * 1024;
    };
    [[nodiscard]] std::unique_ptr<RS_MText> cloneWithOwnedGlyphSources() const;
    // Charge a shared budget on success only. Failure leaves it unchanged; a
    // caller sharing the budget must stop on refusal to bound attempted work.
    [[nodiscard]] std::unique_ptr<RS_MText> cloneWithOwnedGlyphSources(RetainedGlyphBudget& budget) const;

    /** Stage a finite XY translation of the retained display and definition.
     * Returns null on unsupported, unrepresentable or unowned input. Glyph
     * caches are translated without regeneration; the source stays unchanged.
     * Requires strict IEEE binary64 round-to-nearest, without excess precision
     * or known fast/finite-only math modes; unsupported modes are refused.
     * Addition error is bounded by 256 machine epsilons times the smaller of
     * the retained root's XY extent and its smallest primitive feature; point
     * and degenerate features require exact additions. Line lengths retain
     * their old cached values: this translation's coordinate error is bounded,
     * but any pre-existing cache discrepancy is preserved. These checks can
     * refuse small moves at large origins. Distinct
     * points on different features can merge
     * within this error budget; whole-curve topology is not certified. Ordinary
     * clone semantics clear transient selection/highlight flags. Points
     * with stale bounds are refused, because their move recalculates bounds.
     * As with cloneWithOwnedGlyphSources(), inherited root appearance is not
     * transferred. Rotation, scaling and nonzero Z are not supported here.
     */
    [[nodiscard]] std::unique_ptr<RS_MText> cloneWithOwnedGlyphSourcesTranslated(const RS_Vector& offset) const;
    /** As above, additionally limiting each addition's absolute rounding error.
     * The supplied limit must be finite and nonnegative. */
    [[nodiscard]] std::unique_ptr<RS_MText> cloneWithOwnedGlyphSourcesTranslated(const RS_Vector& offset,
                                                                                double maximumAdditionError) const;
    // Charge the shared budget only when the whole translation succeeds.
    [[nodiscard]] std::unique_ptr<RS_MText> cloneWithOwnedGlyphSourcesTranslated(const RS_Vector& offset,
                                                                                double maximumAdditionError,
                                                                                RetainedGlyphBudget& budget) const;


    /**	@return RS2::EntityText */
    RS2::EntityType rtti() const override {
        return RS2::EntityMText;
    }

    /** @return Copy of data that defines the text. */
    RS_MTextData getData() const {
        return m_data;
    }

    void update() override;

    /**
   * Run the Unicode Bidirectional Algorithm (UAX#9) on @p text and return the
   * visual-order permutation: @c result[k] is the logical index of the
   * character that should be rendered at the k-th visual position (left to
   * right). Uses Qt's text engine. Object-replacement characters (U+FFFC) act
   * as neutral placeholders so callers can substitute embedded objects after
   * reordering.
   */
  static std::vector<int>
  computeBidiVisualOrder(const QString &text,
                         Qt::LayoutDirection baseDirection);
    int getNumberOfLines() const;

    RS_Vector getInsertionPoint() const {
        return m_data.insertionPoint;
    }

    void setInsertionPoint(const RS_Vector& v) {
        m_data.insertionPoint = v;
    }

    double getHeight() const {
        return m_data.height;
    }

    void setHeight(const double h) {
        m_data.height = h;
    }

    double getWidth() const {
        return m_data.width;
    }

    void setWidth(const double w) {
        m_data.width = w;
    }

    void setAlignment(int a);
    int getAlignment() const;

    RS_MTextData::VAlign getVAlign() const {
        return m_data.valign;
    }

    void setVAlign(const RS_MTextData::VAlign va) {
        m_data.valign = va;
    }

    RS_MTextData::HAlign getHAlign() const {
        return m_data.halign;
    }

    void setHAlign(const RS_MTextData::HAlign ha) {
        m_data.halign = ha;
    }

    RS_MTextData::MTextDrawingDirection getDrawingDirection() const {
        return m_data.drawingDirection;
    }

    void setDrawingDirection(const RS_MTextData::MTextDrawingDirection direction);

    RS_MTextData::MTextLineSpacingStyle getLineSpacingStyle() const {
        return m_data.lineSpacingStyle;
    }

    void getLineSpacingStyle(const RS_MTextData::MTextLineSpacingStyle v) {
        m_data.lineSpacingStyle = v;
    }

    void setLineSpacingFactor(const double f) {
        m_data.lineSpacingFactor = f;
    }

    double getLineSpacingFactor() const {
        return m_data.lineSpacingFactor;
    }

    void setText(QString t);

    QString getText() const {
        return m_data.text;
    }

    QString getCanonicalText() const { return m_data.textState.source(); }
    const LC_TextEntityState &getTextState() const { return m_data.textState; }
    const LC_TextEntityState::Error &getTextStateError() const { return m_textStateError; }
    LC_TextEntityState::Error importText(const LC_TextEntityState::Import &, const QString &compatibilityInput);
    // compatibilityInput is the legacy interpretation BEFORE one leading
    // alignment directive is stripped, not necessarily the final getText().
    LC_TextEntityState::Error setCanonicalText(const QString &, const QString &compatibilityInput,
                                              const LC_TextEntityState::Convention &);
    const LC_TextProfileBinding &getTextProfile() const { return m_data.textState.profile(); }
    LC_TextEntityState::CurrentProfile getCurrentTextProfile() const { return m_data.textState.currentProfile(); }
    LC_TextProfile::Error replaceTextProfile(const LC_TextProfile::Value &value) { return m_data.textState.replaceProfile(value); }
    LC_TextProfile::Error removeTextProfile() { return m_data.textState.removeProfile(); }
    void resetTextProfile() { m_data.textState.resetProfile(); }
    /**
     * @return @p text, the content of an MText, as one line of plain text: what
     * a TEXT or a single-line ATTRIB can hold of it.
     *
     * The content is read the way a program that knows MTEXT reads it, not the
     * way update() draws it: formatting commands and the braces that scope them
     * are left out, a stack is the text it was typed as, a tab is a space, and
     * a run of line breaks is one space where it stands between two pieces of
     * text. The commands without arguments (underline, overline, strike
     * through, line and column breaks) always count. A command with arguments
     * counts only if it is complete up to its ";", as a paragraph command does
     * in update(); otherwise its backslash is text.
     */
    static QString toPlainLine(const QString& text);
    /** @return "\W<factor>;", which update() reads back as @p factor; nothing for 1 */
    static QString widthFactorCommand(double factor);

    void setStyle(const QString& s) {
        m_data.style = s.isNull() ? QString{} : QString(s.constData(), s.size());
    }

    QString getStyle() const {
        return m_data.style;
    }

    void setAngle(const double a) {
        m_data.angle = a;
    }

    double getAngle() const {
        return m_data.angle;
    }

    double getUsedTextWidth() const {
        return m_usedTextWidth;
    }

    double getUsedTextHeight() const {
        return m_usedTextHeight;
    }

    /**
     * @return true if the text holds a paragraph command ("\\p...;"). Such a
     * command is not drawn and not laid out, so the used width says less about
     * the room the text needs elsewhere than the width it was given.
     */
    bool hasParagraphCommands() const {
        return m_hasParagraphCommands;
    }

    //	virtual double getLength() const {
    //		return -1.0;
    //	}

    /**
   * @return The insertion point as endpoint.
   */
    RS_VectorSolutions getRefPoints() const override;

    void move(const RS_Vector& offset) override;
    void rotate(const RS_Vector& center, double angle) override;
    void rotate(const RS_Vector& center, const RS_Vector& angleVector) override;
    void scale(const RS_Vector& center, const RS_Vector& factor) override;
    void mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) override;
    bool hasEndpointsWithinWindow(const RS_Vector& v1, const RS_Vector& v2) const override;
    void stretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner, const RS_Vector& offset) override;

    friend std::ostream& operator<<(std::ostream& os, const RS_Text& p);

    void draw(RS_Painter* painter) override;
    void drawDraft(RS_Painter* painter) override;
    void moveRef(const RS_Vector& ref, const RS_Vector& offset) override;
    void moveSelectedRef(const RS_Vector& ref, const RS_Vector& offset) override;
protected:
    class LC_TextLine : public RS_EntityContainer {
    public:
        explicit LC_TextLine(RS_EntityContainer* parent = nullptr, const bool owner = true) : RS_EntityContainer(parent, owner) {
        }

        ~LC_TextLine() override = default;

        LC_TextLine* clone() const override;
        const RS_Vector& getTextSize() const;
        void setTextSize(const RS_Vector& v);
        const RS_Vector& getLeftBottomCorner() const;
        void setLeftBottomCorner(const RS_Vector& v);
        const RS_Vector& getBaselineStart() const;
        void setBaselineStart(const RS_Vector& v);
        const RS_Vector& getBaselineEnd() const;
        void setBaselineEnd(const RS_Vector& v);
        void moveBaseline(const RS_Vector& offset);
    protected:
        RS_Vector m_textSize;
        RS_Vector m_leftBottomCorner;
        RS_Vector m_baselineStart;
        RS_Vector m_baselineEnd;
    };

    /**
     * @return The insertion point as endpoint.
     */
    RS_Vector doGetNearestEndpoint(const RS_Vector& coord, double* dist, RS_Entity** entity) const override;
    RS_Vector doGetNearestRef(const RS_Vector& coord, double* dist) const override;
    RS_Vector doGetNearestSelectedRef(const RS_Vector& coord, double* dist) const override;

    /**
     * Per-character record built during the logical-order pass and consumed by
     * flushBidiLine() in visual order after Unicode bidi reordering.
     */
    struct LC_BidiSegment {
      enum Kind { Char, Space, Tab, Stack };
      Kind kind = Char;
      QChar codepoint;         ///< for Char
      RS_Font *font = nullptr; ///< for Char: active font when parsed
      double width = 0.0;      ///< for Space: advance width; for Tab: advance in a right-to-left line
      QString upperText;       ///< for Stack: upper text (super-/numerator)
      QString lowerText;       ///< for Stack: lower text (sub-/denominator)
      double widthFactor = 1.0; ///< horizontal scale set by "\W<factor>;"
    };

    double updateAddLine(LC_TextLine* textLine, int lineCounter, double leadingAdvance);
    void addLetter(LC_TextLine& oneLine, QString letter, RS_Font& font, const RS_Vector& letterSpace, RS_Vector& letterPosition,
                   double widthFactor);
    double flushBidiLine(LC_TextLine &oneLine,
                         std::vector<LC_BidiSegment> &segments,
                         const RS_Vector &letterSpace, RS_Vector &letterPosition);
    void alignVertically();
    static RS_MText* createUpperLower(QString text, const RS_MTextData& data, const RS_Vector& position);
    RS_MTextData m_data;
    LC_TextEntityState::Error m_textStateError;
    LC_TextEntityState::Error applyText(const QString &, bool constructor,
                                      const LC_TextEntityState *preparedState = nullptr);

    /**
     * Text width used by the current contents of this text entity: the widest
     * line, measured over its ink. A left-attached line is measured from the
     * insertion point instead, so that its indentation counts.
     * This property is updated by the update method.
     * @see update
     */
    double m_usedTextWidth = 0.;
    /**
     * Text height used by the current contents of this text entity.
     * This property is updated by the update method.
     * @see update
     */
    double m_usedTextHeight = 0.;
    /** Set by update(): the text holds a paragraph command. */
    bool m_hasParagraphCommands = false;
    void rotateLinesRefs() const;
    RS_Entity* cloneProxy() const override;
};

#endif
