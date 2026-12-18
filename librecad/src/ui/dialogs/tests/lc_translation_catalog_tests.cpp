// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 librecad.org
// Copyright (C) 2026 Dongxu Li (github.com/dxli)

// Issue #3235: the Draw Fast tool, its group in the Options dialog and the Polar
// Snap tooltip showed English text in every language, and a translator could not
// find those strings in the catalogs, because the catalogs had not been refreshed
// with `lupdate` since the strings were added. A string that is absent from a
// catalog can neither be translated nor looked up, so the catalogs of the TRANSLATIONS
// list of librecad/src/src.pro must list them.
//
// The catalogs are read from the source tree, not from the compiled .qm files:
// lrelease leaves out untranslated messages, which is exactly the state a new
// string is in until a translator has worked on it.
//
// Every catalog the project file lists is checked, the regional Spanish ones included:
// lupdate skips a catalog that is not in the current format (<TS version="2.1"> with
// a language), so one left in the old format is never refreshed again.

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QXmlStreamReader>

#include <iterator>
#include <string>

namespace {

struct ExpectedString {
    const char* m_context; // the class whose tr() or form shows the string
    const char* m_source;  // the English text
    const char* m_file;    // where the program has it, relative to the source tree
    const char* m_comment = ""; // Qt disambiguation, when present
};

constexpr const char* ACTION_FACTORY = "librecad/src/ui/main/init/lc_actionfactory.cpp";
constexpr const char* DRAW_FAST = "librecad/src/actions/drawing/draw/line/lc_actiondrawlinedirect.cpp";
constexpr const char* OPTIONS_FORM = "librecad/src/ui/dialogs/settings/options_general/qg_dlgoptionsgeneral.ui";

// The strings the issue names (the Draw Fast and Polar Snap tooltips, the check box
// that hides backup files, and the Draw Fast defaults group), with the rest of the
// Draw Fast prompts and the soft angle snap group that sit next to them.
const ExpectedString EXPECTED[] = {
    {"LC_ActionFactory", "Draw Fast", ACTION_FACTORY},
    {"LC_ActionFactory", "Polar Snap", ACTION_FACTORY},

    {"QG_DlgOptionsGeneral", "Hide backup and autosave files", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Draw Fast Defaults", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Opening marker depth:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral",
     "Length of the perpendicular tick marks drawn on each side of a wall opening "
     "(Draw Fast 'o' / 'opening' command).",
     OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Window offset width:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral",
     "Distance between the wall line and the inner window line in Draw Fast window mode "
     "('w' / 'window' command).",
     OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Door thickness:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral",
     "Thickness of the door slab in Draw Fast door mode. Set to 0 for a single-line door leaf.",
     OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Door swing angle:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral",
     "Arc sweep angle for the door swing in Draw Fast door mode. 90 degrees draws a "
     "quarter-circle; 45 degrees draws a shallower arc.",
     OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Door design:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral",
     "Door symbol style. 'Swing only' draws the leaf and arc. 'Swing with opening line' "
     "also draws a straight line across the full door opening.",
     OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Swing only", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Swing with opening line", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Soft Angle Snap", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Soft Snap sensitivity:", OPTIONS_FORM},

    {"LC_ActionDrawLineDirect", "Specify first point", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Specify next point or type distance", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Cannot undo: Begin of history reached", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Cannot open: draw at least one wall segment first.", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Type opening width", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Click to choose marker side", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Cannot place window: draw at least one wall segment first.", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Type window width", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Click to choose window direction", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Cannot place door: draw at least one wall segment first.", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Type door width", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Move to the swing side and desired hinge, then click", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Click near hinge end", DRAW_FAST},
};

// Messages which used to be passed to widgets as untranslated literals.
const ExpectedString RECENT_UI_STRINGS[] = {
    {"QG_DlgOptionsGeneral", "Preferences", "librecad/src/ui/dialogs/settings/options_general/qg_dlgoptionsgeneral.cpp"},
    {"LC_ActionDrawLineSnake", "Cannot close sequence of lines: Not enough entities defined yet, or already closed.", "librecad/src/actions/drawing/draw/line/lc_action_draw_line_snake.cpp"},
    {"LC_ActionModifyAlignRef", "Second reference point is too close to the first one", "librecad/src/actions/drawing/modify/lc_action_modify_align_ref.cpp"},
    {"LC_ActionModifyAlignRef", "Second target point is too close to the first one", "librecad/src/actions/drawing/modify/lc_action_modify_align_ref.cpp"},
    {"LC_EventHandler", "Expression Syntax Error", "librecad/src/lib/gui/lc_eventhandler.cpp"},
    {"LC_GraphicViewport", "Requested zooming factor out of range. Zooming not changed", "librecad/src/lib/gui/lc_graphicviewport.cpp"},
    {"LC_LayoutTabBar", "Model", "librecad/src/ui/main/lc_layouttabbar.cpp"},
    {"LC_LayoutTabBar", "(unnamed)", "librecad/src/ui/main/lc_layouttabbar.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Degree must be 1-6", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "The spline operation could not be completed.", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_AppWindowDialogsInvoker", "Mouse", "librecad/src/ui/main/support/lc_appwindowdialogsinvoker.cpp"},
    {"LC_AppWindowDialogsInvoker", "Tablet", "librecad/src/ui/main/support/lc_appwindowdialogsinvoker.cpp"},
    {"LC_AppWindowDialogsInvoker", "Trackpad", "librecad/src/ui/main/support/lc_appwindowdialogsinvoker.cpp"},
    {"LC_AppWindowDialogsInvoker", "Touchscreen", "librecad/src/ui/main/support/lc_appwindowdialogsinvoker.cpp"},
    {"LC_LineAngleRelOptionsFiller", "Distance of intersection point from specified line snap point", "librecad/src/ui/action_options/line/lc_line_angle_rel_options_filler.cpp"},
    {"LC_SliceDivideOptionsFiller", "Count of ticks between edges of selected entity", "librecad/src/ui/action_options/line/lc_slice_divide_options_filler.cpp"},
    {"LC_DlgNewWidget", "New Menu", "librecad/src/ui/dialogs/creators/lc_dlg_new_widget.cpp"},
    {"LC_DlgNewWidget", "New Toolbar", "librecad/src/ui/dialogs/creators/lc_dlg_new_widget.cpp"},
    {"LC_DlgQuickSelection", "Error", "librecad/src/ui/dialogs/actions/quick_selection/lc_dlgquickselection.cpp"},
    {"LC_ActionsShortcutsDialog", "Confirmation", "librecad/src/ui/dialogs/settings/shortcuts/lc_actionsshortcutsdialog.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Error", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Invalid Input", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Please enter a valid number.", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Knot Vector Adjusted", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Knot vector size mismatch detected. Regenerated uniform knot vector.", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Invalid Knot", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Knot vector must be non-decreasing", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Cannot Remove", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Cannot remove control point: minimum number required.", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Add before", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Add after", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"LC_PropertiesEditingWidgetSpline", "Delete", "librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp"},
    {"QObject", "Paper settings", "librecad/src/lib/printing/lc_printing.cpp"},
    {"QObject", "Paper size and/or margins have been changed!", "librecad/src/lib/printing/lc_printing.cpp"},
    {"QObject", "Do you want to apply changes to current drawing?", "librecad/src/lib/printing/lc_printing.cpp"},
    {"QObject", "Drawing settings:\n\tsize: %1 x %2 (%3)\n\tmargins: %4, %5, %6, %7\n\nPrinter settings:\n\tsize: %8 x %9 (%10)\n\tmargins: %11, %12, %13, %14\n", "librecad/src/lib/printing/lc_printing.cpp"},
};

// New action hints are registered even where translations are still pending.
const ExpectedString ACTION_PROMPT_STRINGS[] = {
    {"LC_ActionDrawCircleCenterPoint", "Specify point on circle or enter radius", "librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_center_point.cpp"},
    {"LC_ActionDrawArc3Points", "Second point was endpoint", "librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_3points.cpp"},
    {"LC_ActionSplineAppendPoint", "Append to alternative Endpoint", "librecad/src/actions/drawing/draw/spline/lc_action_spline_append_point.cpp"},
    {"LC_ActionDrawGDTFeatureControlFrame", "Specify features data", "librecad/src/actions/drawing/draw/dimensions/lc_actiondrawgdtfeaturecontrolframe.cpp"},
    {"LC_ActionDrawGDTFeatureControlFrame", "Specify feature control frame insertion point", "librecad/src/actions/drawing/draw/dimensions/lc_actiondrawgdtfeaturecontrolframe.cpp"},
    {"LC_ActionUCSCreate", "Specify origin point", "librecad/src/actions/dock_widgets/ucs_list/lc_actionucscreate.cpp"},
    {"LC_ActionUCSCreate", "Specify direction point for X axis", "librecad/src/actions/dock_widgets/ucs_list/lc_actionucscreate.cpp"},
    {"LC_ActionDimOrdinateRebase", "Select Ordinate dimension to rebase (Enter - to complete)", "librecad/src/actions/drawing/draw/dimensions/lc_actiondimordinaterebase.cpp"},
    {"LC_ActionLayerToggle", "Select entity to activate layer", "librecad/src/actions/dock_widgets/layer/lc_actionentitylayertoggle.cpp"},
    {"LC_ActionLayerToggle", "Select entity to toggle layer lock", "librecad/src/actions/dock_widgets/layer/lc_actionentitylayertoggle.cpp"},
    {"LC_ActionLayerToggle", "Select entity to hide other layers", "librecad/src/actions/dock_widgets/layer/lc_actionentitylayertoggle.cpp"},
    {"LC_ActionLayerToggle", "Select entity to toggle layer visibility", "librecad/src/actions/dock_widgets/layer/lc_actionentitylayertoggle.cpp"},
    // The print and construction prompts remain untranslated until their
    // pre-existing swapped action wording can be corrected.
};

// Visible drawing and snap settings translated across supported catalogs.
const ExpectedString DRAWING_SETTINGS_STRINGS[] = {
    {"LC_ActionFactory", "Draw Fast", ACTION_FACTORY},
    {"QG_DlgOptionsGeneral", "Show drawing extents on scrollbars", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Soft Angle Snap", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Soft Snap sensitivity:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Hide backup and autosave files", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Draw Fast Defaults", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Opening marker depth:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Window offset width:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Door thickness:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Door swing angle:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Door design:", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Swing only", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Swing with opening line", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Snap Behavior", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Visual Snap", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Visual Snap Behavior", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Visual Snap Timings", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Visual Snap Content", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "If selected, toolbar angle snap only snaps when the cursor is near the configured angle step.", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Maximum angular distance from the angle step before toolbar angle snap is applied.", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Length of the perpendicular tick marks drawn on each side of a wall opening (Draw Fast 'o' / 'opening' command).", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Distance between the wall line and the inner window line in Draw Fast window mode ('w' / 'window' command).", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Thickness of the door slab in Draw Fast door mode. Set to 0 for a single-line door leaf.", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Arc sweep angle for the door swing in Draw Fast door mode. 90 degrees draws a quarter-circle; 45 degrees draws a shallower arc.", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Door symbol style. 'Swing only' draws the leaf and arc. 'Swing with opening line' also draws a straight line across the full door opening.", OPTIONS_FORM},
};

// Visual-snap settings translated across supported catalogs.
const ExpectedString VISUAL_SNAP_SETTINGS_STRINGS[] = {
    {"QG_DlgOptionsGeneral", "Guiding entities", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Projected snap", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Show labels on guiding entities", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Projected snap point size", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Guiding point size", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Visual snap catch distance", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Distance in screen coordinates that is used for catching visual snap guiding entities", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "If checked, snap point requested by command and specified by the user will be added to visual snap automatically. Otherwise, it should be added manually.", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Add snapped point to visual snap automatically", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Guiding entity label base offset", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Show not snappable guiding entities ", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Size of font, in points, used for displaying labels for guiding entities.", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Color of possible snap point", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Guiding entity label font size", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Color of guide points in visual snap", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Color for guiding entities used in visual snap", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Guiding point", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Offset of the guiding label from projected snap point, in pixels", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "If enabled, labels for visual snap guiding entities will be snown. Otherwise - no labels.", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Involved document entity", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Color of document entities, explicitly added to visual snap", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Size of marker for projected snap point (like intersection), in pixels", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Highlighted point size", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Size of marker used to draw guiding point that is added to visual snap system", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Size of marker for visual snap guiding points, in pixels", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Allow clearing visual snap solution by Right mouse button click", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "If selected, guiding entities will be added for last snapped point only. ", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Only add guides for last", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Manual adding points with CTRL key", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Point adding/removal delay", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Projected point adding delay", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Entity adding/removal delay", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Defines how long the mouse should be over document entity until that entity will be added to visual snap system", OPTIONS_FORM},
};

// Workspace labels used by dock and toolbar area controls.
const ExpectedString WORKSPACE_STRINGS[] = {
    {"LC_ActionFactory", "Left Dock Area", ACTION_FACTORY},
    {"LC_ActionFactory", "Right Dock Area", ACTION_FACTORY},
    {"LC_ActionFactory", "Top Dock Area", ACTION_FACTORY},
    {"LC_ActionFactory", "Bottom Dock Area", ACTION_FACTORY},
    {"LC_ActionFactory", "Floating Widgets", ACTION_FACTORY},
    {"LC_ActionFactory", "Left Toolbar Area", ACTION_FACTORY},
    {"LC_ActionFactory", "Right Toolbar Area", ACTION_FACTORY},
    {"LC_ActionFactory", "Top Toolbar Area", ACTION_FACTORY},
    {"LC_ActionFactory", "Bottom Toolbar Area", ACTION_FACTORY},
    {"LC_ActionFactory", "&Main Menu", ACTION_FACTORY},
    {"LC_MenuFactoryMain", "Dock Areas", "librecad/src/ui/main/init/lc_menufactory_main.cpp"},
    {"LC_MenuFactoryMain", "Toolbar Areas", "librecad/src/ui/main/init/lc_menufactory_main.cpp"},
};

// Coordinate and selection actions shown in the menus and toolbars.
const ExpectedString ACTION_MENU_STRINGS[] = {
    {"LC_ActionFactory", "Open Legacy LibreCAD DXF (UTF-8)...", ACTION_FACTORY},
    {"LC_ActionFactory", "Pick Point X", ACTION_FACTORY},
    {"LC_ActionFactory", "Pick Point Y", ACTION_FACTORY},
    {"LC_ActionFactory", "Relative Point Assistant", ACTION_FACTORY},
    {"LC_ActionFactory", "Radiant Line", ACTION_FACTORY},
    {"LC_ActionFactory", "Select Quick", ACTION_FACTORY},
    {"LC_ActionFactory", "Additive/Exclusive Selection", ACTION_FACTORY},
    {"LC_ActionFactory", "Select Entities", ACTION_FACTORY},
};

// Snap status and action labels, including Qt disambiguation.
const ExpectedString SNAP_STATUS_STRINGS[] = {
    {"RS_Snapper", "Visual", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Angle Ray", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Relative Angle Ray", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Line ray", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Point-Point", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Point-Point Orthogonal", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Endpoint Tangential", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Endpoint Normal", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Tangential One", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Tangential Two", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Distance (Explicit)", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Tangential Distance (Explicit)", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Distance (Point)", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Relative Normal", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Relative Distance", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Relative X", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Relative Y", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Relative Angle", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Restriction Horizontal", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Restriction Vertical", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"LC_ActionFactory", "Polar Snap", ACTION_FACTORY},
    {"LC_ActionFactory", "Snap Visual", ACTION_FACTORY},
    {"LC_ActionFactory", "Toggle Snap Visual Lock", ACTION_FACTORY},
    {"RS_Snapper", "Vertical", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Horizontal", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Orthogonal", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Middle", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "Free", "librecad/src/lib/actions/rs_snapper.cpp"},
    {"RS_Snapper", "None", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Horizontal", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Vertical", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Middle", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
    {"RS_Snapper", "Orthogonal", "librecad/src/lib/actions/rs_snapper.cpp", "visual snap"},
};

// Settings for the relative point input assistant.
const ExpectedString RELATIVE_ASSISTANT_STRINGS[] = {
    {"QG_DlgOptionsGeneral", "Relative Point Input Assistant", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Color for relative point input assistant popup background", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Font size for relative point input assistant, in points", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Remember last used coordinates mode", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Color for relative point input assistant font", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Font used by relative point input assistant popup", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Start in coordinates offset mode", OPTIONS_FORM},
    {"QG_DlgOptionsGeneral", "Background:", OPTIONS_FORM},
};

// Visual-snap and relative-point controls shown in the interface.
const ExpectedString SNAP_RELATIVE_ACTION_STRINGS[] = {
    {"LC_ActionFactory", "Snap Grid", ACTION_FACTORY},
    {"LC_ActionFactory", "Snap Endpoints", ACTION_FACTORY},
    {"LC_ActionFactory", "Snap Entity", ACTION_FACTORY},
    {"LC_ActionFactory", "Show Dynamic Distance Circles", ACTION_FACTORY},
    {"LC_ActionFactory", "Show Distance Tangentials", ACTION_FACTORY},
    {"LC_ActionFactory", "Show Angle Rays", ACTION_FACTORY},
    {"LC_ActionFactory", "Show Angle Relative Rays", ACTION_FACTORY},
    {"LC_ActionFactory", "Add Snap Points", ACTION_FACTORY},
    {"LC_ActionFactory", "Add Last Snap Only", ACTION_FACTORY},
    {"LC_ActionFactory", "Show Far Guides", ACTION_FACTORY},
    {"LC_ActionFactory", "Relative By Distance", ACTION_FACTORY},
    {"LC_ActionFactory", "Relative By Angle", ACTION_FACTORY},
    {"LC_ActionFactory", "Relative By X Offset", ACTION_FACTORY},
    {"LC_ActionFactory", "Relative By Y Offset", ACTION_FACTORY},
    {"LC_ActionFactory", "Relative With X", ACTION_FACTORY},
    {"LC_ActionFactory", "Relative With Y", ACTION_FACTORY},
    {"LC_ActionFactory", "Add Guiding Line", ACTION_FACTORY},
    {"LC_ActionFactory", "Add Guiding Circle", ACTION_FACTORY},
    {"LC_ActionFactory", "Add Guiding Point", ACTION_FACTORY},
};

// Drawing menu labels with existing or newly supplied translations.
const ExpectedString DRAWING_MENU_STRINGS[] = {
    {"LC_MenuFactoryMain", "&Dimensions", "librecad/src/ui/main/init/lc_menufactory_main.cpp"},
    {"LC_MenuFactoryMain", "&Polyline", "librecad/src/ui/main/init/lc_menufactory_main.cpp"},
};

// Width choices are translated when a box is constructed or retranslated.
const ExpectedString WIDTH_LABEL_STRINGS[] = {
    {"QObject", "-Unchanged-", "librecad/src/ui/components/comboboxes/qg_widthbox.cpp"},
    {"QObject", "By Layer", "librecad/src/ui/components/comboboxes/qg_widthbox.cpp"},
    {"QObject", "By Block", "librecad/src/ui/components/comboboxes/qg_widthbox.cpp"},
    {"QObject", "Default", "librecad/src/ui/components/comboboxes/qg_widthbox.cpp"},
};

// Prompts and errors shown while using Draw Fast.
const ExpectedString DRAW_FAST_PROMPT_STRINGS[] = {
    {"LC_ActionDrawLineDirect", "Specify first point", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Specify next point or type distance", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Cannot undo: Begin of history reached", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Cannot open: draw at least one wall segment first.", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Type opening width", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Click to choose marker side", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Cannot place window: draw at least one wall segment first.", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Type window width", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Click to choose window direction", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Cannot place door: draw at least one wall segment first.", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Type door width", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Move to the swing side and desired hinge, then click", DRAW_FAST},
    {"LC_ActionDrawLineDirect", "Click near hinge end", DRAW_FAST},
};

QString sourceTreePath(const QString& relative) {
    return QStringLiteral(LIBRECAD_SOURCE_DIR "/") + relative;
}

// One catalog entry as a set member: the context and the source text, which is all
// QCoreApplication::translate() looks a message up by (the disambiguation comment
// is empty for these strings).
QString entryKey(const QString& context, const QString& source, const QString& comment = {}) {
    const QString key = context + QChar(0x1f) + source;
    return comment.isEmpty() ? key : key + QChar(0x1f) + comment;
}

// True when the catalog is in the current format (<TS version="2.1">). lupdate leaves
// an old-format catalog alone ("won't be updated: it does not specify any target
// languages"), as it did the regional Spanish ones (librecad_es_bo.ts and the like)
// while they were version 2.0 files, so no refresh could reach them.
bool isCurrentFormat(const QString& name) {
    QFile file(sourceTreePath(QStringLiteral("librecad/ts/") + name));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            return xml.name() == u"TS" && xml.attributes().value(QStringLiteral("version")) == u"2.1";
        }
    }
    return false;
}

// The catalogs librecad/src/src.pro lists in TRANSLATIONS, as names relative to the
// librecad/ts directory.
QStringList listedCatalogs() {
    QFile pro(sourceTreePath(QStringLiteral("librecad/src/src.pro")));
    if (!pro.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    const QStringList lines = QString::fromUtf8(pro.readAll()).split('\n');
    static const QRegularExpression entry(QStringLiteral(R"(^\s*\.\./ts/(\w+\.ts)\s*(\\)?\s*$)"));

    QStringList names;
    bool inList = false;
    for (const QString& line : lines) {
        if (!inList) {
            inList = line.trimmed().startsWith(QStringLiteral("TRANSLATIONS"));
            continue;
        }
        const QRegularExpressionMatch match = entry.match(line);
        if (!match.hasMatch()) {
            break;
        }
        names << match.captured(1);
        if (match.captured(2).isEmpty()) {
            break;
        }
    }
    return names;
}

// Every message of a catalog that is not marked vanished or obsolete.
QSet<QString> catalogEntries(const QString& name) {
    QSet<QString> entries;
    QFile file(sourceTreePath(QStringLiteral("librecad/ts/") + name));
    if (!file.open(QIODevice::ReadOnly)) {
        return entries;
    }
    QXmlStreamReader xml(&file);
    QString context;
    QString source;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView tag = xml.name();
        if (tag == u"message") {
            source.clear();
        }
        else if (tag == u"name") {
            // only a context has a <name>
            context = xml.readElementText(QXmlStreamReader::SkipChildElements);
        }
        else if (tag == u"source") {
            source = xml.readElementText(QXmlStreamReader::SkipChildElements);
        }
        else if (tag == u"translation") {
            // <source> comes before <translation>, so the entry is complete here; a
            // plural message has <numerusform> children, which the loop passes over.
            const QStringView type = xml.attributes().value(QStringLiteral("type"));
            if (type != u"vanished" && type != u"obsolete") {
                entries.insert(entryKey(context, source));
            }
        }
    }
    return entries;
}

// Production lrelease includes nonempty unfinished drafts. Match that behavior
// while retaining the exact context, source and Qt disambiguation.
QSet<QString> translatedCatalogEntries(QXmlStreamReader& xml) {
    QSet<QString> entries;
    QString context;
    QString source;
    QString comment;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView tag = xml.name();
        if (tag == u"message") {
            source.clear();
            comment.clear();
        } else if (tag == u"name") {
            context = xml.readElementText(QXmlStreamReader::SkipChildElements);
        } else if (tag == u"source") {
            source = xml.readElementText(QXmlStreamReader::SkipChildElements);
        } else if (tag == u"comment") {
            comment = xml.readElementText(QXmlStreamReader::SkipChildElements);
        } else if (tag == u"translation") {
            const QString type = xml.attributes().value(QStringLiteral("type")).toString();
            const QString translation = xml.readElementText(QXmlStreamReader::IncludeChildElements);
            if (type != u"vanished" && type != u"obsolete" && !translation.trimmed().isEmpty()) {
                entries.insert(entryKey(context, source, comment));
            }
        }
    }
    return entries;
}

// The text of every <string> of a Qt Designer form that uic hands to tr().
QSet<QString> formStrings(const QString& path) {
    QSet<QString> strings;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return strings;
    }
    QXmlStreamReader xml(&file);
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == u"string"
            && xml.attributes().value(QStringLiteral("notr")) != u"true") {
            strings.insert(xml.readElementText(QXmlStreamReader::SkipChildElements));
        }
    }
    return strings;
}

// True when the program has the string: as a <string> of the form, or as a literal
// of the C++ file.
bool programHasString(const ExpectedString& expected) {
    const QString path = sourceTreePath(QString::fromUtf8(expected.m_file));
    const QString text = QString::fromUtf8(expected.m_source);
    if (path.endsWith(QStringLiteral(".ui"))) {
        return formStrings(path).contains(text);
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QString source = QString::fromUtf8(file.readAll());
    if (expected.m_comment[0] != '\0') {
        return source.contains('"' + text + QStringLiteral("\", \"") +
                               QString::fromUtf8(expected.m_comment) + '"');
    }
    return source.contains('"' + text + '"');
}

} // namespace

TEST_CASE("The strings of issue 3235 are in the program", "[translation][catalog]") {
    // Keeps the list above honest: a reworded or moved string has to be updated here,
    // or the catalog check below would pass for a string nobody shows any more.
    for (const ExpectedString& expected : EXPECTED) {
        INFO(expected.m_context << ": \"" << expected.m_source << "\" in " << expected.m_file);
        CHECK(programHasString(expected));
    }
}

TEST_CASE("The catalogs are found", "[translation][catalog]") {
    const QStringList listed = listedCatalogs();

    // 66 catalogs when this test was written; a drop means src.pro changed shape and
    // the tests below would pass for want of catalogs to check.
    REQUIRE(listed.size() >= 60);
    for (const QString& name : listed) {
        INFO(name.toStdString());
        CHECK(QFile::exists(sourceTreePath(QStringLiteral("librecad/ts/") + name)));
    }
}

TEST_CASE("Every catalog is in the current format", "[translation][catalog]") {
    // lupdate skips an old-format catalog: one left in the old format is never
    // refreshed, which is how strings go missing without anyone noticing.
    for (const QString& name : listedCatalogs()) {
        INFO(name.toStdString() << " is not <TS version=\"2.1\">: give it a language and run lupdate");
        CHECK(isCurrentFormat(name));
    }
}

TEST_CASE("Every catalog lists the strings of issue 3235", "[translation][catalog]") {
    const QStringList names = listedCatalogs();
    REQUIRE_FALSE(names.isEmpty());

    for (const QString& name : names) {
        const QSet<QString> entries = catalogEntries(name);
        REQUIRE_FALSE(entries.isEmpty());

        QStringList missing;
        for (const ExpectedString& expected : EXPECTED) {
            const QString context = QString::fromUtf8(expected.m_context);
            const QString source = QString::fromUtf8(expected.m_source);
            if (!entries.contains(entryKey(context, source))) {
                missing << QStringLiteral("%1: \"%2\"").arg(context, source);
            }
        }
        INFO(name.toStdString() << " lacks " << missing.size() << " of "
             << std::size(EXPECTED) << " strings: " << missing.join(QStringLiteral("; ")).toStdString());
        CHECK(missing.isEmpty());
    }
}

TEST_CASE("Newly translatable UI strings are listed in every catalog", "[translation][catalog]") {
    const QStringList names = listedCatalogs();
    REQUIRE_FALSE(names.isEmpty());
    for (const ExpectedString& expected : RECENT_UI_STRINGS) {
        // The final source is assembled from adjacent C++ string literals.
        if (!QString::fromUtf8(expected.m_source).contains('\n')) {
            INFO(expected.m_context << ": \"" << expected.m_source << "\" in " << expected.m_file);
            QFile source(sourceTreePath(QString::fromUtf8(expected.m_file)));
            REQUIRE(source.open(QIODevice::ReadOnly | QIODevice::Text));
            const QString call = QStringLiteral("tr(\"") + QString::fromUtf8(expected.m_source) + QStringLiteral("\")");
            const QString translateCall = QStringLiteral("translate(\"") + QString::fromUtf8(expected.m_context)
                + QStringLiteral("\", \"") + QString::fromUtf8(expected.m_source) + QStringLiteral("\")");
            const QString sourceText = QString::fromUtf8(source.readAll());
            CHECK((sourceText.contains(call) || sourceText.contains(translateCall)));
        }
    }
    for (const QString& name : names) {
        const QSet<QString> entries = catalogEntries(name);
        REQUIRE_FALSE(entries.isEmpty());
        for (const ExpectedString& expected : RECENT_UI_STRINGS) {
            INFO(name.toStdString() << " lacks " << expected.m_context << ": " << expected.m_source);
            CHECK(entries.contains(entryKey(QString::fromUtf8(expected.m_context),
                                            QString::fromUtf8(expected.m_source))));
        }
    }
}

TEST_CASE("New action prompts are translatable and listed in every catalog", "[translation][catalog]") {
    for (const ExpectedString& expected : ACTION_PROMPT_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        QFile source(sourceTreePath(QString::fromUtf8(expected.m_file)));
        REQUIRE(source.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString sourceText = QString::fromUtf8(source.readAll());
        const QString call = QStringLiteral("tr(\"") + QString::fromUtf8(expected.m_source) + QStringLiteral("\")");
        const QString explicitCall = QStringLiteral("translate(\"") + QString::fromUtf8(expected.m_context)
            + QStringLiteral("\", \"") + QString::fromUtf8(expected.m_source) + QStringLiteral("\")");
        CHECK((sourceText.contains(call) || sourceText.contains(explicitCall)));
    }
    const QStringList names = listedCatalogs();
    REQUIRE_FALSE(names.isEmpty());
    for (const QString& name : names) {
        const QSet<QString> entries = catalogEntries(name);
        REQUIRE_FALSE(entries.isEmpty());
        for (const ExpectedString& expected : ACTION_PROMPT_STRINGS) {
            INFO(name.toStdString() << " lacks " << expected.m_context << ": " << expected.m_source);
            CHECK(entries.contains(entryKey(QString::fromUtf8(expected.m_context), QString::fromUtf8(expected.m_source))));
        }
    }
}

TEST_CASE("Catalog coverage follows production translation availability", "[translation][catalog]") {
    QXmlStreamReader xml(QStringLiteral(
        "<TS><context><name>Example</name>"
        "<message><source>Finished</source><translation>Translation</translation></message>"
        "<message><source>Empty</source><translation></translation></message>"
        "<message><source>Draft</source><translation type='unfinished'>Draft</translation></message>"
        "<message><source>Obsolete</source><translation type='obsolete'>Old</translation></message>"
        "<message><source>Commented</source><comment>other meaning</comment><translation>Other</translation></message>"
        "</context></TS>"));
    const QSet<QString> entries = translatedCatalogEntries(xml);
    REQUIRE_FALSE(xml.hasError());
    CHECK(entries.contains(entryKey(QStringLiteral("Example"), QStringLiteral("Finished"))));
    CHECK_FALSE(entries.contains(entryKey(QStringLiteral("Example"), QStringLiteral("Empty"))));
    CHECK(entries.contains(entryKey(QStringLiteral("Example"), QStringLiteral("Draft"))));
    CHECK_FALSE(entries.contains(entryKey(QStringLiteral("Example"), QStringLiteral("Obsolete"))));
    CHECK_FALSE(entries.contains(entryKey(QStringLiteral("Example"), QStringLiteral("Commented"))));
    CHECK(entries.contains(entryKey(QStringLiteral("Example"), QStringLiteral("Commented"), QStringLiteral("other meaning"))));
}

TEST_CASE("Recent UI strings have translations or a language fallback", "[translation][catalog]") {
    const QStringList names = listedCatalogs();
    REQUIRE_FALSE(names.isEmpty());

    for (const ExpectedString& expected : DRAWING_SETTINGS_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    for (const ExpectedString& expected : DRAWING_MENU_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    for (const ExpectedString& expected : SNAP_RELATIVE_ACTION_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    for (const ExpectedString& expected : RELATIVE_ASSISTANT_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    for (const ExpectedString& expected : SNAP_STATUS_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    for (const ExpectedString& expected : ACTION_MENU_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    for (const ExpectedString& expected : WORKSPACE_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    for (const ExpectedString& expected : VISUAL_SNAP_SETTINGS_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    for (const ExpectedString& expected : DRAW_FAST_PROMPT_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    for (const ExpectedString& expected : WIDTH_LABEL_STRINGS) {
        INFO(expected.m_context << ": " << expected.m_source);
        CHECK(programHasString(expected));
    }

    QHash<QString, QSet<QString>> catalogs;
    for (const QString& name : names) {
        QFile file(sourceTreePath(QStringLiteral("librecad/ts/") + name));
        INFO(name.toStdString());
        REQUIRE(file.open(QIODevice::ReadOnly));
        QXmlStreamReader xml(&file);
        const auto entries = translatedCatalogEntries(xml);
        REQUIRE_FALSE(xml.hasError());
        catalogs.insert(name, entries);
    }

    for (const QString& name : names) {
        const QString locale = name.mid(QStringLiteral("librecad_").size()).chopped(3);
        const QString language = locale.section('_', 0, 0);
        if (language == u"en") {
            continue;
        }
        // loadTranslation installs the base before the regional catalog, so a
        // missing regional entry may be supplied by the same-language base.
        const QString baseName = QStringLiteral("librecad_") + language + QStringLiteral(".ts");
        const auto& local = catalogs[name];
        const auto base = catalogs.value(baseName);
        QStringList missing;
        const auto checkCoverage = [&](const auto& strings) {
            for (const ExpectedString& expected : strings) {
                const QString key = entryKey(QString::fromUtf8(expected.m_context), QString::fromUtf8(expected.m_source),
                                             QString::fromUtf8(expected.m_comment));
                if (!local.contains(key) && !base.contains(key)) {
                    missing << QStringLiteral("%1: \"%2\"").arg(QString::fromUtf8(expected.m_context),
                                                                   QString::fromUtf8(expected.m_source));
                }
            }
        };
        checkCoverage(RECENT_UI_STRINGS);
        checkCoverage(DRAWING_SETTINGS_STRINGS);
        checkCoverage(VISUAL_SNAP_SETTINGS_STRINGS);
        checkCoverage(RELATIVE_ASSISTANT_STRINGS);
        checkCoverage(ACTION_PROMPT_STRINGS);
        checkCoverage(WORKSPACE_STRINGS);
        checkCoverage(ACTION_MENU_STRINGS);
        checkCoverage(SNAP_RELATIVE_ACTION_STRINGS);
        checkCoverage(DRAWING_MENU_STRINGS);
        checkCoverage(SNAP_STATUS_STRINGS);
        checkCoverage(WIDTH_LABEL_STRINGS);
        checkCoverage(DRAW_FAST_PROMPT_STRINGS);
        INFO(name.toStdString() << " lacks translations: " << missing.join(QStringLiteral("; ")).toStdString());
        CHECK(missing.isEmpty());
    }
}
