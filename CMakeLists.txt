cmake_minimum_required (VERSION 3.28)
project (LibreCAD VERSION 2.2.2)

set (CMAKE_CXX_STANDARD 17)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (Boost_DEBUG OFF)

##LOCAL -----
#set (LOCAL_BUILD "sand1024_")
#if (LOCAL_BUILD STREQUAL "sand1024")
#    set (CMAKE_VERBOSE_MAKEFILE ON)
#    set (MIN_GW_PATH_PREFIX "d:\\Qt\\QT6\\6.9.0\\msvc2022_64")
#    set (BOOST_DIR "r:\\boost_1_84_0")
#    set (BOOST_ROOT "r:\\boost_1_84_0")
#    set (Boost_DIR "r:\\boost_1_84_0")
#    set (Boost_INCLUDE_DIR "r:\\boost_1_84_0")
#    set (CMAKE_PREFIX_PATH "${MIN_GW_PATH_PREFIX}\\lib\\cmake\\Qt6")
#    set (Qt6_DIR "${MIN_GW_PATH_PREFIX}\\lib\\cmake\\Qt6")
#    set (Qt6Core_DIR "${MIN_GW_PATH_PREFIX}\\lib\\cmake\\Qt6Core")
#    set (Qt6Svg_DIR "${MIN_GW_PATH_PREFIX}\\lib\\cmake\\Qt6Svg")
#    set (Qt6CoreTools_DIR "${MIN_GW_PATH_PREFIX}\\lib\\cmake\\Qt6CoreTools")
#    set (Qt6Gui_DIR "${MIN_GW_PATH_PREFIX}\\lib\\cmake\\QtGui")
#    set (QtNetwork_DIR "${MIN_GW_PATH_PREFIX}\\lib\\cmake\\QtNetwork")
#    set (CMAKE_INSTALL_PREFIX "R:/LC_BUILD_PROD")
#endif ()
##local end ------

# Set policies
if(POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
endif()

set (CMAKE_INCLUDE_CURRENT_DIR ON)
set (CMAKE_AUTOUIC_OPTIONS --connections string)

set (CMAKE_AUTOMOC ON)
set (CMAKE_AUTOUIC ON)
set (CMAKE_AUTORCC ON)

add_compile_definitions(QC_APPDIR=librecad)
add_compile_definitions (MUPARSER_STATIC)
add_compile_definitions (LC_VERSION=2.2.2.6-alpha)
add_compile_definitions (LC_PRERELEASE=true)
add_compile_definitions (QT_USE_QSTRINGBUILDER)

option (NO_TIMESTAMP "Omit build date from the binary (reproducible builds)" OFF)
if (NO_TIMESTAMP)
	add_compile_definitions(NO_TIMESTAMP)
endif ()

if (MSVC)
    #    add_compile_options(/bigobj)
    #    add_compile_options(/Zi /MT /EHsc /Oy- /Ob0)
    #    add_compile_options(/Zi)
endif ()

# Suppress WrapVulkanHeaders warning
set(WrapVulkanHeaders_FIND_QUIETLY ON)
find_package(WrapVulkanHeaders QUIET)

# Explicitly disable Vulkan to avoid warnings
set(QT_NO_VULKAN 1)
find_package (Qt6 COMPONENTS Gui Core Widgets PrintSupport Svg Network REQUIRED)
find_package (Qt6 REQUIRED COMPONENTS LinguistTools)

# --- macOS: drop the removed AGL.framework from Qt's link interface ---------
# AGL.framework was removed from macOS SDKs (macOS 26 / Tahoe).  Qt ≤ 6.8.3
# and ≤ 6.9.1 still reference it via FindWrapOpenGL.cmake, which does:
#   target_link_libraries(WrapOpenGL::WrapOpenGL INTERFACE "-framework AGL")
# putting "-framework AGL" into INTERFACE_LINK_LIBRARIES of WrapOpenGL::WrapOpenGL,
# which is transitively linked by Qt6::Gui, Qt6::Widgets, etc.
# Fixed upstream in Qt 6.8.4 / 6.9.2 (commit cdb33c3d).  This workaround
# strips any AGL reference from INTERFACE_LINK_LIBRARIES of all Qt6 targets.
if(APPLE)
    set_property(GLOBAL PROPERTY _lc_agl_seen "")
    function(_lc_strip_agl _tgt)
        if(NOT TARGET "${_tgt}")
            return()
        endif()
        get_property(_seen GLOBAL PROPERTY _lc_agl_seen)
        if("${_tgt}" IN_LIST _seen)
            return()
        endif()
        set_property(GLOBAL APPEND PROPERTY _lc_agl_seen "${_tgt}")

        # AGL lives in INTERFACE_LINK_LIBRARIES (set by target_link_libraries
        # on the INTERFACE IMPORTED target WrapOpenGL::WrapOpenGL).
        # Use list(FILTER) to exclude any item containing "AGL" — this catches
        # "-framework AGL", bare "AGL", and $<LINK_LIBRARY:framework,AGL>.
        get_target_property(_libs "${_tgt}" INTERFACE_LINK_LIBRARIES)
        if(_libs)
            set(_filtered ${_libs})
            list(FILTER _filtered EXCLUDE REGEX "AGL")
            if(NOT "${_filtered}" STREQUAL "${_libs}")
                set_target_properties("${_tgt}" PROPERTIES
                    INTERFACE_LINK_LIBRARIES "${_filtered}")
            endif()
            # Recurse into the (unfiltered) dependency list so transitive
            # deps like WrapOpenGL::WrapOpenGL -> Qt6::Gui are also swept.
            foreach(_dep IN LISTS _libs)
                _lc_strip_agl("${_dep}")
            endforeach()
        endif()
    endfunction()

    message(STATUS "macOS: stripping removed AGL.framework from Qt6 link interfaces")
    # Sweep all imported targets found by find_package(Qt6), then explicitly
    # hit the Qt6 modules and WrapOpenGL::WrapOpenGL (the AGL source).
    get_property(_lc_imported DIRECTORY PROPERTY IMPORTED_TARGETS)
    foreach(_lc_t IN LISTS _lc_imported)
        _lc_strip_agl("${_lc_t}")
    endforeach()
    foreach(_lc_qt_mod Qt6::Core Qt6::Gui Qt6::Widgets Qt6::PrintSupport
                     Qt6::Svg Qt6::Network WrapOpenGL::WrapOpenGL)
        _lc_strip_agl("${_lc_qt_mod}")
    endforeach()
endif()
# ---------------------------------------------------------------------------

# LibreCAD only uses header-only Boost components.  The Windows CI installs
# Boost from the source archive, which provides headers but no BoostConfig.cmake.
find_path(Boost_INCLUDE_DIR
    NAMES boost/version.hpp
    HINTS
        "${BOOST_ROOT}"
        "$ENV{BOOST_ROOT}"
        "${Boost_ROOT}"
        "$ENV{Boost_ROOT}"
        "${BOOST_INCLUDEDIR}"
        "$ENV{BOOST_INCLUDEDIR}"
    PATH_SUFFIXES include
)
if(NOT Boost_INCLUDE_DIR)
    message(FATAL_ERROR "Boost headers not found. Set BOOST_ROOT or Boost_INCLUDE_DIR to a directory containing boost/version.hpp.")
endif()
set(Boost_INCLUDE_DIRS "${Boost_INCLUDE_DIR}")

include(cmake/LibreCADOpenType.cmake)

# Define all sources (as before)
file (GLOB_RECURSE AUTO_EXCLUDED_SOURCES
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/debug/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/creation/*.*"
      "${PROJECT_SOURCE_DIR}/libraries/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/engine/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/engine/clipboard/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/engine/document/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/engine/overlays/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/engine/undo/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/engine/utils/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/fileio/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/information/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/gui/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/math/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/modification/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/printing/*.*"
      "${PROJECT_SOURCE_DIR}/librecad/src/lib/scripting/*.*"
)

set (SHARED_INCLUDES
     ${Boost_INCLUDE_DIRS}
     libraries/jwwlib/src
     libraries/lciconengine
     libraries/libdxfrw/src
     libraries/libdxfrw/src/intern
     libraries/muparser/include
     libraries/shapelib/src
     librecad/res/arrows
     librecad/res/controls
     librecad/res/dxf
     librecad/res/gdt
     librecad/res/icons
     librecad/res/images
     librecad/src/actions
     librecad/src/actions/dock_widgets
     librecad/src/actions/dock_widgets/block
     librecad/src/actions/dock_widgets/cad
     librecad/src/actions/dock_widgets/entity_info
     librecad/src/actions/dock_widgets/layer
     librecad/src/actions/dock_widgets/library
     librecad/src/actions/dock_widgets/ucs_list
     librecad/src/actions/dock_widgets/workspaces
     librecad/src/actions/drawing
     librecad/src/actions/drawing/draw
     librecad/src/actions/drawing/draw/arc
     librecad/src/actions/drawing/draw/circle
     librecad/src/actions/drawing/draw/curve
     librecad/src/actions/drawing/draw/dimensions
     librecad/src/actions/drawing/draw/ellipse
     librecad/src/actions/drawing/draw/hatch
     librecad/src/actions/drawing/draw/image
     librecad/src/actions/drawing/draw/line
     librecad/src/actions/drawing/draw/line/misc
     librecad/src/actions/drawing/draw/line/shapes
     librecad/src/actions/drawing/draw/line/shapes/polygon
     librecad/src/actions/drawing/draw/line/shapes/rect
     librecad/src/actions/drawing/draw/misc
     librecad/src/actions/drawing/draw/point
     librecad/src/actions/drawing/draw/polygon
     librecad/src/actions/drawing/draw/polyline
     librecad/src/actions/drawing/draw/rect
     librecad/src/actions/drawing/draw/spline
     librecad/src/actions/drawing/draw/text
     librecad/src/actions/drawing/edit
     librecad/src/actions/drawing/info
     librecad/src/actions/drawing/modify
     librecad/src/actions/drawing/pen
     librecad/src/actions/drawing/pick
     librecad/src/actions/drawing/rel_zero
     librecad/src/actions/drawing/selection
     librecad/src/actions/drawing/snap
     librecad/src/actions/drawing/zoom
     librecad/src/actions/file
     librecad/src/actions/options
     librecad/src/actions/print_preview
     librecad/src/cmd
     librecad/src/lib/actions
     librecad/src/lib/actions/visual_snap
     librecad/src/lib/actions/options
     librecad/src/lib/creation
     librecad/src/lib/debug
     librecad/src/lib/engine
     librecad/src/lib/engine/clipboard
     librecad/src/lib/engine/document
     librecad/src/lib/engine/document/blocks
     librecad/src/lib/engine/document/container
     librecad/src/lib/engine/document/dimstyles
     librecad/src/lib/engine/document/dimstyles/builder
     librecad/src/lib/engine/document/dimstyles/export
     librecad/src/lib/engine/document/entities
     librecad/src/lib/engine/document/entities/support
     librecad/src/lib/engine/document/fonts
     librecad/src/lib/engine/document/layers
     librecad/src/lib/engine/document/linetypes
     librecad/src/lib/engine/document/selection
     librecad/src/lib/engine/document/patterns
     librecad/src/lib/engine/document/textstyles
     librecad/src/lib/engine/document/ucs
     librecad/src/lib/engine/document/variables
     librecad/src/lib/engine/document/views
     librecad/src/lib/engine/overlays
     librecad/src/lib/engine/overlays/angles_base
     librecad/src/lib/engine/overlays/crosshair
     librecad/src/lib/engine/overlays/highlight
     librecad/src/lib/engine/overlays/info_cursor
     librecad/src/lib/engine/overlays/overlay_box
     librecad/src/lib/engine/overlays/preview
     librecad/src/lib/engine/overlays/references
     librecad/src/lib/engine/overlays/ucs_mark
     librecad/src/lib/engine/settings
     librecad/src/lib/engine/undo
     librecad/src/lib/engine/utils
     librecad/src/lib/fileio
     librecad/src/lib/filters
     librecad/src/lib/generators
     librecad/src/lib/generators/image
     librecad/src/lib/generators/layers
     librecad/src/lib/generators/makercamsvg
     librecad/src/lib/gui
     librecad/src/lib/gui/grid
     librecad/src/lib/gui/render
     librecad/src/lib/gui/render/headless
     librecad/src/lib/gui/render/widget
     librecad/src/lib/information
     librecad/src/lib/math
     librecad/src/lib/modification
     librecad/src/lib/printing
     librecad/src/lib/properties
     librecad/src/lib/scripting
     librecad/src/lib/selection
     librecad/src/lib/selection/metaentity
     librecad/src/lib/selection/metaentity/entities
     librecad/src/main
     librecad/src/main/console_dxf2pdf
     librecad/src/plugins
     librecad/src/plugins/intern
     librecad/src/test
     librecad/src/ui
     librecad/src/ui/action_options
     librecad/src/ui/action_options/circle
     librecad/src/ui/action_options/curve
     librecad/src/ui/action_options/dimensions
     librecad/src/ui/action_options/draw
     librecad/src/ui/action_options/edit
     librecad/src/ui/action_options/ellipse
     librecad/src/ui/action_options/image
     librecad/src/ui/action_options/info
     librecad/src/ui/action_options/insert
     librecad/src/ui/action_options/line
     librecad/src/ui/action_options/misc
     librecad/src/ui/action_options/modify
     librecad/src/ui/action_options/other
     librecad/src/ui/action_options/point
     librecad/src/ui/action_options/polygon
     librecad/src/ui/action_options/polyline
     librecad/src/ui/action_options/print_preview
     librecad/src/ui/action_options/rect
     librecad/src/ui/action_options/select
     librecad/src/ui/action_options/selection
     librecad/src/ui/action_options/snap
     librecad/src/ui/action_options/spline
     librecad/src/ui/action_options/text
     librecad/src/ui/actions
     librecad/src/ui/components
     librecad/src/ui/components/comboboxes
     librecad/src/ui/components/containers
     librecad/src/ui/components/creators
     librecad/src/ui/components/layouts
     librecad/src/ui/components/pen
     librecad/src/ui/components/relative_position_assistant
     librecad/src/ui/components/status_bar
     librecad/src/ui/components/toolbars
     librecad/src/ui/components/utils
     librecad/src/ui/dialogs
     librecad/src/ui/dialogs/actions
     librecad/src/ui/dialogs/actions/modify
     librecad/src/ui/dialogs/actions/quick_selection
     librecad/src/ui/dialogs/creators
     librecad/src/ui/dialogs/entity
     librecad/src/ui/dialogs/file
     librecad/src/ui/dialogs/file/export
     librecad/src/ui/dialogs/file/export/image
     librecad/src/ui/dialogs/file/export/layers
     librecad/src/ui/dialogs/file/export/makercam
     librecad/src/ui/dialogs/file/export_layers
     librecad/src/ui/dialogs/main
     librecad/src/ui/dialogs/settings
     librecad/src/ui/dialogs/settings/device_options
     librecad/src/ui/dialogs/settings/dimstyles
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/support
     librecad/src/ui/dialogs/settings/options_device
     librecad/src/ui/dialogs/settings/options_drawing
     librecad/src/ui/dialogs/settings/options_general
     librecad/src/ui/dialogs/settings/options_widget
     librecad/src/ui/dialogs/settings/shortcuts
     librecad/src/ui/dock_widgets
     librecad/src/ui/dock_widgets/block_widget
     librecad/src/ui/dock_widgets/cad
     librecad/src/ui/dock_widgets/command_line
     librecad/src/ui/dock_widgets/entity_info
     librecad/src/ui/dock_widgets/layer_widget
     librecad/src/ui/dock_widgets/layers_tree
     librecad/src/ui/dock_widgets/library_widget
     librecad/src/ui/dock_widgets/pen_palette
     librecad/src/ui/dock_widgets/pen_wizard
     librecad/src/ui/dock_widgets/ucs_list
     librecad/src/ui/dock_widgets/views_list
     librecad/src/ui/dock_widgets/workspaces
     librecad/src/ui/dock_widgets/property_sheet
     librecad/src/ui/dock_widgets/property_sheet/entity_info
     librecad/src/ui/dock_widgets/property_sheet/lib
     librecad/src/ui/dock_widgets/property_sheet/lib/properties
     librecad/src/ui/dock_widgets/property_sheet/lib/view
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/sheet
     librecad/src/ui/dock_widgets/property_sheet/properties
     librecad/src/ui/dock_widgets/property_sheet/properties/action
     librecad/src/ui/dock_widgets/property_sheet/properties/bool
     librecad/src/ui/dock_widgets/property_sheet/properties/color
     librecad/src/ui/dock_widgets/property_sheet/properties/double
     librecad/src/ui/dock_widgets/property_sheet/properties/enum
     librecad/src/ui/dock_widgets/property_sheet/properties/int
     librecad/src/ui/dock_widgets/property_sheet/properties/layer
     librecad/src/ui/dock_widgets/property_sheet/properties/linetype
     librecad/src/ui/dock_widgets/property_sheet/properties/linewidth
     librecad/src/ui/dock_widgets/property_sheet/properties/rsvector
     librecad/src/ui/dock_widgets/property_sheet/properties/rect
     librecad/src/ui/dock_widgets/property_sheet/properties/string
     librecad/src/ui/dock_widgets/property_sheet/metaentity
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document
     librecad/src/ui/main
     librecad/src/ui/main/fontviewer
     librecad/src/ui/main/init
     librecad/src/ui/main/persistence
     librecad/src/ui/main/release_check
     librecad/src/ui/main/support
     librecad/src/ui/main/workspaces
     librecad/src/ui/view
)

set (LIBRECAD_RES
     librecad/res/arrows/arrows.qrc
     librecad/res/controls/controls.qrc
     librecad/res/dxf/dxf.qrc
     librecad/res/gdt/gdt.qrc
     librecad/res/icons/icons.qrc
     librecad/res/images/images.qrc
     licenses/licenses.qrc
)

include("${CMAKE_CURRENT_SOURCE_DIR}/libraries/libdxfrw/libdxfrw_sources.cmake")

set(LIBRECAD_DXFRW_FILTER_SOURCES
    librecad/src/lib/filters/rs_filterdxfrw.cpp
    librecad/src/lib/filters/lc_filterdxfrwdwgstorage.cpp
    librecad/src/lib/filters/lc_filterdxfrwdwgstoragereceipts.cpp
    librecad/src/lib/filters/lc_filterdxfrwdwgadmission.cpp
    librecad/src/lib/filters/lc_filterdxfrwdwgentitywrites.cpp
    librecad/src/lib/filters/lc_filterdxfrwimporttables.cpp
    librecad/src/lib/filters/lc_filterdxfrwimportgeometry.cpp
    librecad/src/lib/filters/lc_filterdxfrwimportcurves.cpp
    librecad/src/lib/filters/lc_filterdxfrwimportannotations.cpp
    librecad/src/lib/filters/lc_filterdxfrwextdata.cpp
    librecad/src/lib/filters/lc_filterdxfrwimportobjects.cpp
    librecad/src/lib/filters/lc_filterdxfrwexport.cpp
    librecad/src/lib/filters/lc_filterdxfrwexportclasses.cpp
    librecad/src/lib/filters/lc_filterdxfrwexporttables.cpp
    librecad/src/lib/filters/lc_filterdxfrwexportobjects.cpp
    librecad/src/lib/filters/lc_filterdxfrwobjectreferences.cpp
    librecad/src/lib/filters/lc_filterdxfrwobjectreplay.cpp
    librecad/src/lib/filters/lc_filterdxfrwdwgclassobjects.cpp
    librecad/src/lib/filters/lc_filterdxfrwexportentities.cpp
    librecad/src/lib/filters/lc_filterdxfrwexportreconstruct.cpp
    librecad/src/lib/filters/lc_filterdxfrwentitywriters.cpp
    librecad/src/lib/filters/lc_filterdxfrwannotationwriters.cpp
    librecad/src/lib/filters/lc_filterdxfrwdwgobjectrecords.cpp
    librecad/src/lib/filters/lc_filterdxfrwinsertattribsidecar.cpp
    librecad/src/lib/filters/lc_filterdxfrwoffsetcurves.cpp
)

# Shared sources: All from SOURCES except main, consoles, and tests
set (SHARED_SOURCES
     libraries/jwwlib/src/dl_attributes.h
     libraries/jwwlib/src/dl_codes.h
     libraries/jwwlib/src/dl_creationinterface.h
     libraries/jwwlib/src/dl_entities.h
     libraries/jwwlib/src/dl_exception.h
     libraries/jwwlib/src/dl_extrusion.h
     libraries/jwwlib/src/dl_jww.cpp
     libraries/jwwlib/src/dl_jww.h
     libraries/jwwlib/src/dl_writer.h
     libraries/jwwlib/src/dl_writer_ascii.cpp
     libraries/jwwlib/src/dl_writer_ascii.h
     libraries/jwwlib/src/jwtype.h
     libraries/jwwlib/src/jwwdoc.cpp
     libraries/jwwlib/src/jwwdoc.h
     # Vendored shapelib 1.6.3 (compiled as C++17; Phase 1b of the SHP native
     # filter plan).  Sources listed directly here, mirroring jwwlib.
     libraries/shapelib/src/dbfopen.cpp
     libraries/shapelib/src/safileio.cpp
     libraries/shapelib/src/shapefil.h
     libraries/shapelib/src/shapefil_private.h
     libraries/shapelib/src/shpopen.cpp
    ${LIBDXFRW_ALL_FILES}
     librecad/src/actions/dock_widgets/block/rs_actionblocksadd.cpp
     librecad/src/actions/dock_widgets/block/rs_actionblocksadd.h
     librecad/src/actions/dock_widgets/block/rs_actionblocksattributes.cpp
     librecad/src/actions/dock_widgets/block/rs_actionblocksattributes.h
     librecad/src/actions/dock_widgets/block/rs_actionblockscreate.cpp
     librecad/src/actions/dock_widgets/block/rs_actionblockscreate.h
     librecad/src/actions/dock_widgets/block/rs_actionblocksedit.cpp
     librecad/src/actions/dock_widgets/block/rs_actionblocksedit.h
     librecad/src/actions/dock_widgets/block/rs_actionblocksfreezeall.cpp
     librecad/src/actions/dock_widgets/block/rs_actionblocksfreezeall.h
     librecad/src/actions/dock_widgets/block/lc_action_block_insert.cpp
     librecad/src/actions/dock_widgets/block/lc_action_block_insert.h
     librecad/src/actions/dock_widgets/block/rs_actionblocksremove.cpp
     librecad/src/actions/dock_widgets/block/rs_actionblocksremove.h
     librecad/src/actions/dock_widgets/block/rs_actionblockssave.cpp
     librecad/src/actions/dock_widgets/block/rs_actionblockssave.h
     librecad/src/actions/dock_widgets/block/rs_actionblockstoggleview.cpp
     librecad/src/actions/dock_widgets/block/rs_actionblockstoggleview.h
     librecad/src/actions/dock_widgets/entity_info/lc_actioninfopickcoordinates.cpp
     librecad/src/actions/dock_widgets/layer/lc_actionentitylayerbase.cpp
     librecad/src/actions/dock_widgets/layer/lc_actionentitylayerbase.h
     librecad/src/actions/dock_widgets/layer/lc_actionentitylayertoggle.cpp
     librecad/src/actions/dock_widgets/layer/lc_actionlayerscmd.cpp
     librecad/src/actions/dock_widgets/layer/lc_actionlayerscmd.h
     librecad/src/actions/dock_widgets/layer/lc_actionlayersexport.cpp
     librecad/src/actions/dock_widgets/layer/lc_actionlayersexport.h
     librecad/src/actions/dock_widgets/layer/lc_actionlayerstoggleconstruction.cpp
     librecad/src/actions/dock_widgets/layer/lc_actionlayerstoggleconstruction.h
     librecad/src/actions/dock_widgets/layer/rs_actionlayersadd.cpp
     librecad/src/actions/dock_widgets/layer/rs_actionlayersadd.h
     librecad/src/actions/dock_widgets/layer/rs_actionlayersedit.cpp
     librecad/src/actions/dock_widgets/layer/rs_actionlayersedit.h
     librecad/src/actions/dock_widgets/layer/rs_actionlayersfreezeall.cpp
     librecad/src/actions/dock_widgets/layer/rs_actionlayersfreezeall.h
     librecad/src/actions/dock_widgets/layer/rs_actionlayerslockall.cpp
     librecad/src/actions/dock_widgets/layer/rs_actionlayerslockall.h
     librecad/src/actions/dock_widgets/layer/rs_actionlayersremove.cpp
     librecad/src/actions/dock_widgets/layer/rs_actionlayersremove.h
     librecad/src/actions/dock_widgets/layer/rs_actionlayerstogglelock.cpp
     librecad/src/actions/dock_widgets/layer/rs_actionlayerstogglelock.h
     librecad/src/actions/dock_widgets/layer/rs_actionlayerstoggleprint.cpp
     librecad/src/actions/dock_widgets/layer/rs_actionlayerstoggleprint.h
     librecad/src/actions/dock_widgets/layer/rs_actionlayerstoggleview.cpp
     librecad/src/actions/dock_widgets/layer/rs_actionlayerstoggleview.h
     librecad/src/actions/dock_widgets/library/lc_action_block_library_insert.cpp
     librecad/src/actions/dock_widgets/library/lc_action_block_library_insert.h
     librecad/src/actions/dock_widgets/ucs_list/lc_actionucsbydimordinate.cpp
     librecad/src/actions/dock_widgets/ucs_list/lc_actionucsbydimordinate.h
     librecad/src/actions/dock_widgets/ucs_list/lc_actionucscreate.cpp
     librecad/src/actions/dock_widgets/ucs_list/lc_actionucscreate.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_2points_radius.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_2points_radius.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_base.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_base.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_by_arc.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_center_point.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_center_point.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_2points.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_2points.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_3points.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_3points.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_center_radius.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_center_radius.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_inscribe.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_inscribe.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_tangental_1entity_2points.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_tangental_1entity_2points.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_tangental_2entities_radius.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_tangental_2entities_radius.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_tangental_2entities_1point.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_tangental_2entities_1point.h
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_tangental_3entities.cpp
     librecad/src/actions/drawing/draw/circle/lc_action_draw_circle_tangental_3entities.h
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_angle.cpp
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_angle.h
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_base.cpp
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_base.h
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_height.cpp
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_height.h
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_length.cpp
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_length.h
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_radius.cpp
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_2points_radius.h
     librecad/src/actions/drawing/draw/curve/lc_actiondrawhyperbolafp.cpp
     librecad/src/actions/drawing/draw/curve/lc_actiondrawparabola4points.cpp
     librecad/src/actions/drawing/draw/curve/lc_actiondrawparabolaFD.cpp
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_center_point_param.cpp
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_center_point_param.h
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_3points.cpp
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_3points.h
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_tangential.cpp
     librecad/src/actions/drawing/draw/arc/lc_action_draw_arc_tangential.h
     librecad/src/actions/drawing/draw/curve/lc_actiondrawdual.cpp
     librecad/src/actions/drawing/draw/curve/lc_actiondrawdual.h
     librecad/src/actions/drawing/draw/curve/lc_action_draw_line_freehand.cpp
     librecad/src/actions/drawing/draw/curve/lc_action_draw_line_freehand.h
     librecad/src/actions/drawing/draw/dimensions/lc_actioncircledimbase.cpp
     librecad/src/actions/drawing/draw/dimensions/lc_actioncircledimbase.h
     librecad/src/actions/drawing/draw/dimensions/lc_actiondimarc.cpp
     librecad/src/actions/drawing/draw/dimensions/lc_actiondimarc.h
     librecad/src/actions/drawing/draw/dimensions/lc_actiondimlinearbase.cpp
     librecad/src/actions/drawing/draw/dimensions/lc_actiondimordinate.cpp
     librecad/src/actions/drawing/draw/dimensions/lc_actiondimordinate.h
     librecad/src/actions/drawing/draw/dimensions/lc_actiondimordinaterebase.cpp
     librecad/src/actions/drawing/draw/dimensions/lc_actiondimordinaterebase.h
     librecad/src/actions/drawing/draw/dimensions/lc_actiondimstyleapply.cpp
     librecad/src/actions/drawing/draw/dimensions/lc_actiondimstyleapply.h
     librecad/src/actions/drawing/draw/dimensions/lc_actiondrawdimbaseline.cpp
     librecad/src/actions/drawing/draw/dimensions/lc_actiondrawdimbaseline.h
     librecad/src/actions/drawing/draw/dimensions/lc_actiondrawgdtfeaturecontrolframe.cpp
     librecad/src/actions/drawing/draw/dimensions/lc_actiondrawgdtfeaturecontrolframe.h
     librecad/src/actions/drawing/draw/dimensions/lc_actionselectdimordinatesameorigin.cpp
     librecad/src/actions/drawing/draw/dimensions/lc_actionselectdimordinatesameorigin.h
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimaligned.cpp
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimaligned.h
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimangular.cpp
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimangular.h
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimdiametric.cpp
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimdiametric.h
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimension.cpp
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimension.h
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimleader.cpp
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimleader.h
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimlinear.cpp
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimlinear.h
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimradial.cpp
     librecad/src/actions/drawing/draw/dimensions/rs_actiondimradial.h
     librecad/src/actions/drawing/draw/dimensions/rs_actiontoolregeneratedimensions.cpp
     librecad/src/actions/drawing/draw/dimensions/rs_actiontoolregeneratedimensions.h
     librecad/src/actions/drawing/draw/ellipse/lc_action_draw_ellipse_1point.cpp
     librecad/src/actions/drawing/draw/ellipse/lc_action_draw_ellipse_1point.h
     librecad/src/actions/drawing/draw/ellipse/rs_actiondrawellipse4points.cpp
     librecad/src/actions/drawing/draw/ellipse/rs_actiondrawellipse4points.h
     librecad/src/actions/drawing/draw/ellipse/lc_action_draw_ellipse_axis.cpp
     librecad/src/actions/drawing/draw/ellipse/lc_action_draw_ellipse_axis.h
     librecad/src/actions/drawing/draw/ellipse/rs_actiondrawellipsecenter3points.cpp
     librecad/src/actions/drawing/draw/ellipse/rs_actiondrawellipsecenter3points.h
     librecad/src/actions/drawing/draw/ellipse/rs_actiondrawellipsefocipoint.cpp
     librecad/src/actions/drawing/draw/ellipse/rs_actiondrawellipsefocipoint.h
     librecad/src/actions/drawing/draw/ellipse/rs_actiondrawellipseinscribe.cpp
     librecad/src/actions/drawing/draw/ellipse/rs_actiondrawellipseinscribe.h
     librecad/src/actions/drawing/draw/hatch/rs_actiondrawhatch.cpp
     librecad/src/actions/drawing/draw/hatch/rs_actiondrawhatch.h
     librecad/src/actions/drawing/draw/image/lc_action_draw_image.cpp
     librecad/src/actions/drawing/draw/image/lc_action_draw_image.h
     librecad/src/actions/drawing/draw/line/lc_abstractactiondrawline.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_angle_rel.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_angle_rel.h
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_from_point_to_line.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_snake.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_snake.h
     librecad/src/actions/drawing/draw/line/lc_action_draw_slice_divide.cpp
     librecad/src/actions/drawing/draw/line/misc/lc_action_draw_bounding_box.cpp
     librecad/src/actions/drawing/draw/line/misc/lc_action_draw_bounding_box.h
     librecad/src/actions/drawing/draw/line/misc/lc_action_draw_center_mark.cpp
     librecad/src/actions/drawing/draw/line/misc/lc_action_draw_center_mark.h
     librecad/src/actions/drawing/draw/line/misc/lc_action_draw_center_line.cpp
     librecad/src/actions/drawing/draw/line/misc/lc_action_draw_center_line.h
     librecad/src/actions/drawing/draw/line/misc/lc_action_draw_line_radiant.h
     librecad/src/actions/drawing/draw/line/misc/lc_action_draw_line_radiant.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line.h
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_angle.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_angle.h
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_bisector.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_bisector.h
     librecad/src/actions/drawing/draw/line/lc_actiondrawlinedirect.cpp
     librecad/src/actions/drawing/draw/line/lc_actiondrawlinedirect.h
     librecad/src/actions/drawing/draw/line/rs_actiondrawlinehorvert.cpp
     librecad/src/actions/drawing/draw/line/rs_actiondrawlinehorvert.h
     librecad/src/actions/drawing/draw/line/rs_actiondrawlineorthtan.cpp
     librecad/src/actions/drawing/draw/line/rs_actiondrawlineorthtan.h
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_parallel.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_parallel.h
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_parallel_through.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_parallel_through.h
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_rel_angle.cpp
     librecad/src/actions/drawing/draw/line/lc_action_draw_line_rel_angle.h
     librecad/src/actions/drawing/draw/line/rs_actiondrawlinetangent1.cpp
     librecad/src/actions/drawing/draw/line/rs_actiondrawlinetangent1.h
     librecad/src/actions/drawing/draw/line/rs_actiondrawlinetangent2.cpp
     librecad/src/actions/drawing/draw/line/rs_actiondrawlinetangent2.h
     librecad/src/actions/drawing/draw/point/lc_action_draw_points_line.cpp
     librecad/src/actions/drawing/draw/point/lc_action_draw_points_line.h
     librecad/src/actions/drawing/draw/point/lc_action_draw_points_lattice.cpp
     librecad/src/actions/drawing/draw/point/lc_action_draw_points_lattice.h
     librecad/src/actions/drawing/edit/lc_action_edit_paste_to_points.cpp
     librecad/src/actions/drawing/edit/lc_action_edit_paste_to_points.h
     librecad/src/actions/drawing/selection/lc_action_select_points.cpp
     librecad/src/actions/drawing/selection/lc_action_select_points.h
     librecad/src/actions/drawing/draw/point/lc_action_draw_point.cpp
     librecad/src/actions/drawing/draw/point/lc_action_draw_point.h
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_center_tan.cpp
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_center_tan.h
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_side_side.cpp
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_side_side.h
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_base.cpp
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_base.h
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_star.cpp
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_center_corner.cpp
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_center_corner.h
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_corner_corner.cpp
     librecad/src/actions/drawing/draw/polygon/lc_action_draw_polygon_corner_corner.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_arcs_to_lines.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_arcs_to_lines.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_change_segment_type.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_change_segment_type.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_delete_base.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_draw_polyline.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_draw_polyline.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_add.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_add.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_append.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_append.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_delete_node.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_delete_node.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_delete_node_between.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_delete_node_between.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_equidistant.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_equidistant.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_from_segment.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_from_segment.h
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_trim.cpp
     librecad/src/actions/drawing/draw/polyline/lc_action_polyline_trim.h
     librecad/src/actions/drawing/draw/rect/lc_action_draw_rectangle_abstract.cpp
     librecad/src/actions/drawing/draw/rect/lc_action_draw_rectangle_abstract.h
     librecad/src/actions/drawing/draw/rect/lc_action_draw_rectangle_1point.cpp
     librecad/src/actions/drawing/draw/rect/lc_action_draw_rectangle_2points.cpp
     librecad/src/actions/drawing/draw/rect/lc_action_draw_rectangle_2points.h
     librecad/src/actions/drawing/draw/rect/lc_action_draw_rectangle_3points.cpp
     librecad/src/actions/drawing/draw/rect/lc_action_draw_rectangle_3points.h
     librecad/src/actions/drawing/draw/rect/lc_action_draw_rectangle_simple.cpp
     librecad/src/actions/drawing/draw/rect/lc_action_draw_rectangle_simple.h
     librecad/src/actions/drawing/draw/spline/lc_action_draw_spline_points.cpp
     librecad/src/actions/drawing/draw/spline/lc_action_draw_spline_points.h
     librecad/src/actions/drawing/draw/spline/lc_action_spline_remove_points.cpp
     librecad/src/actions/drawing/draw/spline/lc_action_spline_remove_points.h
     librecad/src/actions/drawing/draw/spline/lc_action_spline_add_point.cpp
     librecad/src/actions/drawing/draw/spline/lc_action_spline_add_point.h
     librecad/src/actions/drawing/draw/spline/lc_action_spline_append_point.cpp
     librecad/src/actions/drawing/draw/spline/lc_action_spline_append_point.h
     librecad/src/actions/drawing/draw/spline/lc_action_spline_modify_explode.cpp
     librecad/src/actions/drawing/draw/spline/lc_action_spline_modify_explode.h
     librecad/src/actions/drawing/draw/spline/lc_action_spline_from_polyline.cpp
     librecad/src/actions/drawing/draw/spline/lc_action_spline_from_polyline.h
     librecad/src/actions/drawing/draw/spline/lc_action_spline_modify_base.cpp
     librecad/src/actions/drawing/draw/spline/lc_action_spline_modify_base.h
     librecad/src/actions/drawing/draw/spline/lc_action_spline_remove_between.cpp
     librecad/src/actions/drawing/draw/spline/lc_action_spline_remove_between.h
     librecad/src/actions/drawing/draw/spline/lc_action_draw_spline.cpp
     librecad/src/actions/drawing/draw/spline/lc_action_draw_spline.h
     librecad/src/actions/drawing/draw/text/lc_action_draw_mtext.cpp
     librecad/src/actions/drawing/draw/text/lc_action_draw_mtext.h
     librecad/src/actions/drawing/draw/text/lc_action_draw_text.cpp
     librecad/src/actions/drawing/draw/text/lc_action_draw_text.h
     librecad/src/actions/drawing/edit/lc_action_edit_paste_transform.cpp
     librecad/src/actions/drawing/edit/lc_action_edit_paste_transform.h
     librecad/src/actions/drawing/edit/lc_action_edit_copy_cut.cpp
     librecad/src/actions/drawing/edit/lc_action_edit_copy_cut.h
     librecad/src/actions/drawing/edit/lc_action_edit_undo_redo.cpp
     librecad/src/actions/drawing/edit/lc_action_edit_undo_redo.h
     librecad/src/actions/drawing/info/lc_actioninfo3pointsangle.cpp
     librecad/src/actions/drawing/info/lc_actioninfo3pointsangle.h
     librecad/src/actions/drawing/info/lc_actioninfopoint.cpp
     librecad/src/actions/drawing/info/lc_actioninfopoint.h
     librecad/src/actions/drawing/info/lc_actioninfoproperties.cpp
     librecad/src/actions/drawing/info/rs_actioninfoangle.cpp
     librecad/src/actions/drawing/info/rs_actioninfoangle.h
     librecad/src/actions/drawing/info/rs_actioninfoarea.cpp
     librecad/src/actions/drawing/info/rs_actioninfoarea.h
     librecad/src/actions/drawing/info/rs_actioninfodist.cpp
     librecad/src/actions/drawing/info/rs_actioninfodist.h
     librecad/src/actions/drawing/info/lc_action_info_dist_point_to_entity.cpp
     librecad/src/actions/drawing/info/lc_action_info_dist_point_to_entity.h
     librecad/src/actions/drawing/info/rs_actioninfoinside.cpp
     librecad/src/actions/drawing/info/rs_actioninfoinside.h
     librecad/src/actions/drawing/info/rs_actioninfototallength.cpp
     librecad/src/actions/drawing/info/rs_actioninfototallength.h
     librecad/src/actions/drawing/lc_abstractactionwithpreview.cpp
     librecad/src/actions/drawing/lc_abstractactionwithpreview.h
     librecad/src/actions/drawing/modify/lc_action_modify_align.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_align.h
     librecad/src/actions/drawing/modify/lc_action_modify_align_ref.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_align_ref.h
     librecad/src/actions/drawing/modify/lc_action_modify_align_single.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_align_single.h
     librecad/src/actions/drawing/modify/lc_action_modify_base.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_base.h
     librecad/src/actions/drawing/modify/lc_action_modify_break_divide.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_break_divide.h
     librecad/src/actions/drawing/modify/lc_action_modify_duplicate.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_duplicate.h
     librecad/src/actions/drawing/modify/lc_action_modify_line_gap.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_line_join.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_move_adjust.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_move_adjust.h
     librecad/src/actions/drawing/modify/lc_action_block_explode.cpp
     librecad/src/actions/drawing/modify/lc_action_block_explode.h
     librecad/src/actions/drawing/modify/lc_action_modify_attributes.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_attributes.h
     librecad/src/actions/drawing/modify/lc_action_modify_bevel.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_bevel.h
     librecad/src/actions/drawing/modify/lc_action_modify_cut.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_cut.h
     librecad/src/actions/drawing/modify/lc_action_modify_delete.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_delete.h
     librecad/src/actions/drawing/modify/lc_action_modify_delete_free.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_delete_free.h
     librecad/src/actions/drawing/modify/lc_action_modify_entity.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_entity.h
     librecad/src/actions/drawing/modify/lc_action_modify_explode_text.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_explode_text.h
     librecad/src/actions/drawing/modify/lc_action_modify_mirror.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_mirror.h
     librecad/src/actions/drawing/modify/lc_action_modify_move.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_move.h
     librecad/src/actions/drawing/modify/lc_action_modify_move_rotate.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_move_rotate.h
     librecad/src/actions/drawing/modify/lc_action_modify_offset.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_offset_preview.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_offset_worker.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_offset.h
     librecad/src/actions/drawing/modify/lc_action_offsetcurve_updatesource.cpp
     librecad/src/actions/drawing/modify/lc_action_offsetcurve_updatesource_pick.cpp
     librecad/src/actions/drawing/modify/lc_action_offsetcurve_updatesource.h
     librecad/src/actions/drawing/modify/lc_action_offsetcurve_restoreoriginal.cpp
     librecad/src/actions/drawing/modify/lc_action_offsetcurve_restoreoriginal.h
     librecad/src/actions/drawing/modify/lc_action_modify_revert_direction.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_revert_direction.h
     librecad/src/actions/drawing/modify/lc_action_modify_rotate.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_rotate.h
     librecad/src/actions/drawing/modify/lc_action_modify_rotate_twice.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_rotate_twice.h
     librecad/src/actions/drawing/modify/lc_action_modify_round.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_round.h
     librecad/src/actions/drawing/modify/lc_action_modify_scale.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_scale.h
     librecad/src/actions/drawing/modify/lc_action_modify_stretch.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_stretch.h
     librecad/src/actions/drawing/modify/lc_action_modify_trim.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_trim.h
     librecad/src/actions/drawing/modify/lc_action_modify_trim_batch.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_trim_batch.h
     librecad/src/actions/drawing/modify/lc_action_modify_trim_amount.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_trim_amount.h
     librecad/src/actions/drawing/modify/lc_action_modify_order.cpp
     librecad/src/actions/drawing/modify/lc_action_modify_order.h
     librecad/src/actions/drawing/pen/lc_actionpenapply.cpp
     librecad/src/actions/drawing/pen/lc_actionpenpick.cpp
     librecad/src/actions/drawing/pen/lc_actionpensyncactivebylayer.cpp
     librecad/src/actions/drawing/pen/lc_actionpensyncactivebylayer.h
     librecad/src/actions/drawing/pick/lc_actioninteractivepickangle.cpp
     librecad/src/actions/drawing/pick/lc_actioninteractivepickangle.h
     librecad/src/actions/drawing/pick/lc_actioninteractivepickbase.cpp
     librecad/src/actions/drawing/pick/lc_actioninteractivepickbase.h
     librecad/src/actions/drawing/pick/lc_actioninteractivepickdistance.cpp
     librecad/src/actions/drawing/pick/lc_actioninteractivepickdistance.h
     librecad/src/actions/drawing/pick/lc_actioninteractivepickposition.cpp
     librecad/src/actions/drawing/pick/lc_actioninteractivepickposition.h
     librecad/src/actions/drawing/rel_zero/rs_actionlockrelativezero.cpp
     librecad/src/actions/drawing/rel_zero/rs_actionlockrelativezero.h
     librecad/src/actions/drawing/rel_zero/rs_actionsetrelativezero.cpp
     librecad/src/actions/drawing/rel_zero/rs_actionsetrelativezero.h
     librecad/src/actions/drawing/rs_actiondefault.cpp
     librecad/src/actions/drawing/rs_actiondefault.h
     librecad/src/actions/drawing/selection/lc_action_select_generic.cpp
     librecad/src/actions/drawing/selection/lc_action_select_generic.h
     librecad/src/actions/drawing/selection/lc_action_select_mode_toggle.cpp
     librecad/src/actions/drawing/selection/lc_action_select_mode_toggle.h
     librecad/src/actions/drawing/selection/lc_action_select_quick.cpp
     librecad/src/actions/drawing/selection/lc_action_select_single_entity_base.cpp
     librecad/src/actions/drawing/selection/lc_action_select_single_entity_base.h
     librecad/src/actions/drawing/selection/lc_action_select_all.cpp
     librecad/src/actions/drawing/selection/lc_action_select_all.h
     librecad/src/actions/drawing/selection/lc_action_select_contour.cpp
     librecad/src/actions/drawing/selection/lc_action_select_contour.h
     librecad/src/actions/drawing/selection/lc_action_select_intersected.cpp
     librecad/src/actions/drawing/selection/lc_action_select_intersected.h
     librecad/src/actions/drawing/selection/lc_action_select_invert.cpp
     librecad/src/actions/drawing/selection/lc_action_select_invert.h
     librecad/src/actions/drawing/selection/lc_action_select_layer.cpp
     librecad/src/actions/drawing/selection/lc_action_select_layer.h
     librecad/src/actions/drawing/selection/lc_action_select_single.cpp
     librecad/src/actions/drawing/selection/lc_action_select_single.h
     librecad/src/actions/drawing/selection/lc_action_select_window.cpp
     librecad/src/actions/drawing/selection/lc_action_select_window.h
     librecad/src/actions/drawing/snap/lc_actionsnapmiddlemanual.cpp
     librecad/src/actions/drawing/snap/rs_actionsnapintersectionmanual.cpp
     librecad/src/actions/drawing/snap/rs_actionsnapintersectionmanual.h
     librecad/src/actions/drawing/zoom/rs_actionzoomauto.cpp
     librecad/src/actions/drawing/zoom/rs_actionzoomauto.h
     librecad/src/actions/drawing/zoom/rs_actionzoomin.cpp
     librecad/src/actions/drawing/zoom/rs_actionzoomin.h
     librecad/src/actions/drawing/zoom/rs_actionzoompan.cpp
     librecad/src/actions/drawing/zoom/rs_actionzoompan.h
     librecad/src/actions/drawing/zoom/rs_actionzoomprevious.cpp
     librecad/src/actions/drawing/zoom/rs_actionzoomprevious.h
     librecad/src/actions/drawing/zoom/rs_actionzoomredraw.cpp
     librecad/src/actions/drawing/zoom/rs_actionzoomredraw.h
     librecad/src/actions/drawing/zoom/rs_actionzoomscroll.cpp
     librecad/src/actions/drawing/zoom/rs_actionzoomscroll.h
     librecad/src/actions/drawing/zoom/rs_actionzoomwindow.cpp
     librecad/src/actions/drawing/zoom/rs_actionzoomwindow.h
     librecad/src/actions/file/lc_actionfileexportmakercam.cpp
     librecad/src/actions/file/lc_actionfileexportmakercam.h
     librecad/src/actions/options/rs_actionoptionsdrawing.cpp
     librecad/src/actions/options/rs_actionoptionsdrawing.h
     librecad/src/actions/print_preview/rs_actionprintpreview.cpp
     librecad/src/actions/print_preview/rs_actionprintpreview.h
     librecad/src/cmd/lc_commandItems.h
     librecad/src/cmd/rs_commands.cpp
     librecad/src/cmd/rs_commands.h
     librecad/src/lib/actions/lc_actioncontext.cpp
     librecad/src/lib/actions/lc_actioncontext.h
     librecad/src/lib/actions/lc_actioninfomessagebuilder.cpp
     librecad/src/lib/actions/lc_actioninfomessagebuilder.h
     librecad/src/lib/actions/lc_actionpreselectionawarebase.cpp
     librecad/src/lib/actions/lc_actionpreselectionawarebase.h
     librecad/src/lib/actions/lc_modifiersinfo.cpp
     librecad/src/lib/actions/lc_modifiersinfo.h
     librecad/src/lib/actions/lc_overlayboxaction.cpp
     librecad/src/lib/actions/lc_overlayboxaction.h
     librecad/src/lib/actions/lc_undoabledocumentmodificationaction.cpp
     librecad/src/lib/actions/lc_undoabledocumentmodificationaction.h
     librecad/src/lib/actions/rs_actioninterface.cpp
     librecad/src/lib/actions/rs_actioninterface.h
     librecad/src/lib/actions/rs_actionselectbase.cpp
     librecad/src/lib/actions/rs_actionselectbase.h
     librecad/src/lib/actions/rs_previewactioninterface.cpp
     librecad/src/lib/actions/rs_previewactioninterface.h
     librecad/src/lib/actions/rs_snapper.cpp
     librecad/src/lib/actions/rs_snapper.h
     librecad/src/lib/creation/lc_creation_arc.cpp
     librecad/src/lib/creation/lc_creation_arc.h
     librecad/src/lib/creation/lc_creation_circle.cpp
     librecad/src/lib/creation/lc_creation_circle.h
     librecad/src/lib/creation/lc_creation_ellipse.cpp
     librecad/src/lib/creation/lc_creation_ellipse.h
     librecad/src/lib/creation/rs_creation.cpp
     librecad/src/lib/creation/rs_creation.h
     librecad/src/lib/debug/rs_debug.cpp
     librecad/src/lib/debug/rs_debug.h
     librecad/src/lib/engine/clipboard/rs_clipboard.cpp
     librecad/src/lib/engine/clipboard/rs_clipboard.h
     librecad/src/lib/engine/document/blocks/rs_block.cpp
     librecad/src/lib/engine/document/blocks/rs_block.h
     librecad/src/lib/engine/document/blocks/rs_blocklist.cpp
     librecad/src/lib/engine/document/blocks/rs_blocklist.h
     librecad/src/lib/engine/document/blocks/rs_blocklistlistener.h
     librecad/src/lib/engine/document/container/lc_containertraverser.cpp
     librecad/src/lib/engine/document/container/lc_containertraverser.h
     librecad/src/lib/engine/document/container/lc_loopclassifier.cpp
     librecad/src/lib/engine/document/container/lc_loopclassifier.h
     librecad/src/lib/engine/document/container/lc_looputils.cpp
     librecad/src/lib/engine/document/container/lc_looputils.h
     librecad/src/lib/engine/document/container/lc_patternlinededup.cpp
     librecad/src/lib/engine/document/container/lc_patternlinededup.h
     librecad/src/lib/engine/document/container/lc_pathbuilder.h
     librecad/src/lib/engine/document/container/lc_pathbuilder.cpp
     librecad/src/lib/engine/document/container/rs_entitycontainer.cpp
     librecad/src/lib/engine/document/container/rs_entitycontainer.h
     librecad/src/lib/engine/document/dimstyles/lc_dimarrowregistry.cpp
     librecad/src/lib/engine/document/dimstyles/lc_dimarrowregistry.h
     librecad/src/lib/engine/document/dimstyles/lc_dimstyle.cpp
     librecad/src/lib/engine/document/dimstyles/lc_dimstyle.h
     librecad/src/lib/engine/document/dimstyles/lc_dimstyleslist.cpp
     librecad/src/lib/engine/document/dimstyles/lc_dimstyleslist.h
     librecad/src/lib/engine/document/dimstyles/lc_dimstyletovariablesmapper.cpp
     librecad/src/lib/engine/document/dimstyles/lc_dimstyletovariablesmapper.h
     librecad/src/lib/engine/document/dxf_format.h
     librecad/src/lib/engine/document/entities/lc_cachedlengthentity.cpp
     librecad/src/lib/engine/document/entities/lc_cachedlengthentity.h
     librecad/src/lib/engine/document/entities/lc_dimarc.cpp
     librecad/src/lib/engine/document/entities/lc_dimarc.h
     librecad/src/lib/engine/document/entities/lc_dimordinate.cpp
     librecad/src/lib/engine/document/entities/lc_dimordinate.h
     librecad/src/lib/engine/document/entities/lc_extentitydata.cpp
     librecad/src/lib/engine/document/entities/lc_extentitydata.h
     librecad/src/lib/engine/document/entities/lc_hyperbola.cpp
     librecad/src/lib/engine/document/entities/lc_hyperbola.h
     librecad/src/lib/engine/document/entities/lc_parabola.cpp
     librecad/src/lib/engine/document/entities/lc_rect.cpp
     librecad/src/lib/engine/document/entities/lc_rect.h
     librecad/src/lib/engine/document/entities/lc_secondmoment.h
     librecad/src/lib/engine/document/entities/lc_momentquadrature.cpp
     librecad/src/lib/engine/document/entities/lc_momentquadrature.h
     librecad/src/lib/engine/document/entities/lc_curvejet.h
     librecad/src/lib/engine/document/entities/lc_curveoffset.cpp
     librecad/src/lib/engine/document/entities/lc_curveoffsetadapters.cpp
     librecad/src/lib/engine/document/entities/lc_curveoffsetbranches.cpp
     librecad/src/lib/engine/document/entities/lc_curveoffsetmaterializer.cpp
     librecad/src/lib/engine/document/entities/lc_curveoffsetregion.cpp
     librecad/src/lib/engine/document/entities/lc_curveoffsettrim.cpp
     librecad/src/lib/engine/document/entities/lc_curveoffsetengine.h
     librecad/src/lib/engine/document/entities/lc_curveoffsetadapters.h
     librecad/src/lib/engine/document/entities/lc_curveoffset.h
     librecad/src/lib/engine/document/entities/lc_curveoffsetinternal.h
     librecad/src/lib/engine/document/entities/lc_ellipseoffsetgeometry.cpp
     librecad/src/lib/engine/document/entities/lc_ellipseoffsetcritical.cpp
     librecad/src/lib/engine/document/entities/lc_ellipseoffsetreference.cpp
     librecad/src/lib/engine/document/entities/lc_ellipseoffsetcachebounds.cpp
     librecad/src/lib/engine/document/entities/lc_ellipseoffsetcachecheck.cpp
     librecad/src/lib/engine/document/entities/lc_ellipseoffsetgeometrydetail.h
     librecad/src/lib/engine/document/entities/lc_ellipseoffsetgeometry.h
     librecad/src/lib/engine/document/entities/lc_offsetcurve.cpp
     librecad/src/lib/engine/document/entities/lc_offsetcurve.h
     librecad/src/lib/engine/document/entities/lc_offsetcurve_internal.h
     librecad/src/lib/engine/document/entities/lc_scaledtolerance.h
     librecad/src/lib/engine/document/entities/lc_offsetsource.cpp
     librecad/src/lib/engine/document/entities/lc_offsetsource.h
     librecad/src/lib/engine/document/entities/lc_offsetworkerwire.cpp
     librecad/src/lib/engine/document/entities/lc_offsetworkerwire.h
     librecad/src/lib/offset_worker/lc_offsetworkerrequest.cpp
     librecad/src/lib/offset_worker/lc_offsetworkerrequest.h
     librecad/src/lib/offset_worker/lc_offsetworkersourcecache.cpp
     librecad/src/lib/offset_worker/lc_offsetworkersourcecache.h
     librecad/src/lib/offset_worker/lc_offsetworkerresult.cpp
     librecad/src/lib/offset_worker/lc_offsetworkerresult.h
     librecad/src/lib/offset_worker/lc_offsetworkerclient.cpp
     librecad/src/lib/offset_worker/lc_offsetworkerclient.h
     librecad/src/lib/offset_worker/lc_offsetworkercompletion.cpp
     librecad/src/lib/offset_worker/lc_offsetworkeredit.cpp
     librecad/src/lib/offset_worker/lc_offsetworkeredit.h
     librecad/src/lib/engine/document/entities/lc_offsetcurvereadutils.h
     librecad/src/lib/engine/document/entities/lc_offsetcurvegrips.cpp
     librecad/src/lib/engine/document/entities/lc_offsetcurvegrips.h
     librecad/src/lib/engine/document/entities/lc_offsetcurvesnaps.cpp
     librecad/src/lib/engine/document/entities/lc_offsetcurvetransform.cpp
     librecad/src/lib/engine/document/entities/lc_offsetcurvetransform.h
     librecad/src/lib/engine/document/entities/lc_offsetcurveagain.cpp
     librecad/src/lib/engine/document/entities/lc_offsetcurveagain.h
     librecad/src/lib/engine/document/entities/lc_offsetcachecontacts.cpp
     librecad/src/lib/engine/document/entities/lc_offsetcachecontacts.h
     librecad/src/lib/engine/document/entities/lc_offsetcontactmatching.cpp
     librecad/src/lib/engine/document/entities/lc_offsetcontactmatching.h
     librecad/src/lib/engine/document/entities/lc_offsetpathsearch.cpp
     librecad/src/lib/engine/document/entities/lc_offsetpathsearch.h
     librecad/src/lib/engine/document/entities/lc_parametriccurveintersection.cpp
     librecad/src/lib/engine/document/entities/lc_certifiedcurveintersection.cpp
     librecad/src/lib/engine/document/entities/lc_curveintersectiondetail.h
     librecad/src/lib/engine/document/entities/lc_parametriccurveintersection.h
     librecad/src/lib/engine/document/entities/lc_offsetoutputbudget.cpp
     librecad/src/lib/engine/document/entities/lc_offsetoutputbudget.h
     librecad/src/lib/engine/document/entities/lc_offsetresultcheck.cpp
     librecad/src/lib/engine/document/entities/lc_offsetresultcheck.h
     librecad/src/lib/engine/document/entities/lc_splinehelper.cpp
     librecad/src/lib/engine/document/entities/lc_splinehelper.h
     librecad/src/lib/engine/document/entities/lc_splinemidpoint.h
     librecad/src/lib/engine/document/entities/lc_splinepoints.cpp
     librecad/src/lib/engine/document/entities/lc_splinepointsoffset.cpp
     librecad/src/lib/engine/document/entities/lc_splinepointsintersection.cpp
     librecad/src/lib/engine/document/entities/lc_splinepointsdetail.h
     librecad/src/lib/engine/document/entities/lc_splinepointsfittangents.cpp
     librecad/src/lib/engine/document/entities/lc_splinepoints.h
     librecad/src/lib/engine/document/entities/lc_tolerance.cpp
     librecad/src/lib/engine/document/entities/lc_tolerance.h
     librecad/src/lib/engine/document/entities/rs_arc.cpp
     librecad/src/lib/engine/document/entities/rs_arc.h
     librecad/src/lib/engine/document/entities/rs_atomicentity.cpp
     librecad/src/lib/engine/document/entities/rs_atomicentity.h
     librecad/src/lib/engine/document/entities/rs_circle.cpp
     librecad/src/lib/engine/document/entities/rs_circle.h
     librecad/src/lib/engine/document/entities/rs_constructionline.cpp
     librecad/src/lib/engine/document/entities/rs_constructionline.h
     librecad/src/lib/engine/document/entities/rs_dimaligned.cpp
     librecad/src/lib/engine/document/entities/rs_dimaligned.h
     librecad/src/lib/engine/document/entities/rs_dimangular.cpp
     librecad/src/lib/engine/document/entities/rs_dimangular.h
     librecad/src/lib/engine/document/entities/rs_dimdiametric.cpp
     librecad/src/lib/engine/document/entities/rs_dimdiametric.h
     librecad/src/lib/engine/document/entities/rs_dimension.cpp
     librecad/src/lib/engine/document/entities/rs_dimension.h
     librecad/src/lib/engine/document/entities/rs_dimlinear.cpp
     librecad/src/lib/engine/document/entities/rs_dimlinear.h
     librecad/src/lib/engine/document/entities/rs_dimradial.cpp
     librecad/src/lib/engine/document/entities/rs_dimradial.h
     librecad/src/lib/engine/document/entities/rs_ellipse.cpp
     librecad/src/lib/engine/document/entities/rs_ellipse.h
     librecad/src/lib/engine/document/entities/rs_entity.cpp
     librecad/src/lib/engine/document/entities/rs_entity.h
     librecad/src/lib/engine/document/entities/lc_hatchdensity.cpp
     librecad/src/lib/engine/document/entities/lc_hatchdensity.h
     librecad/src/lib/engine/document/entities/rs_hatch.cpp
     librecad/src/lib/engine/document/entities/rs_hatch.h
     librecad/src/lib/engine/document/entities/rs_image.cpp
     librecad/src/lib/engine/document/entities/rs_image.h
        librecad/src/lib/engine/document/entities/lc_wipeout.cpp
    librecad/src/lib/engine/document/entities/lc_wipeout.h
    librecad/src/lib/engine/document/entities/lc_insert_transform.cpp
    librecad/src/lib/engine/document/entities/lc_insert_transform.h
    librecad/src/lib/engine/document/entities/lc_insertexpansionvalidation.h
     librecad/src/lib/engine/document/entities/rs_insert.cpp
     librecad/src/lib/engine/document/entities/rs_insert.h
     librecad/src/lib/engine/document/entities/rs_leader.cpp
     librecad/src/lib/engine/document/entities/rs_leader.h
     librecad/src/lib/engine/document/entities/lc_mleader.cpp
    librecad/src/lib/engine/document/entities/lc_mleader.h
    librecad/src/lib/engine/document/entities/lc_textbidi.cpp
    librecad/src/lib/engine/document/entities/lc_textbidi.h
    librecad/src/lib/engine/document/entities/lc_textdocument.cpp
    librecad/src/lib/engine/document/entities/lc_textdocument.h
    librecad/src/lib/engine/document/entities/lc_textsourcecodec.cpp
    librecad/src/lib/engine/document/entities/lc_textsourcecodec.h
    librecad/src/lib/engine/document/entities/lc_textentitystate.cpp
    librecad/src/lib/engine/document/entities/lc_textentitystate.h
    librecad/src/lib/engine/document/entities/lc_textlayout.cpp
    librecad/src/lib/engine/document/entities/lc_textlayout.h
    librecad/src/lib/engine/document/entities/lc_textoutline.cpp
    librecad/src/lib/engine/document/entities/lc_textoutline.h
    librecad/src/lib/engine/document/entities/lc_textprofile.cpp
    librecad/src/lib/engine/document/entities/lc_textprofile.h
    librecad/src/lib/engine/document/entities/lc_textprofilebinding.cpp
    librecad/src/lib/engine/document/entities/lc_textprofilebinding.h
    librecad/src/lib/engine/document/entities/lc_textruns.cpp
    librecad/src/lib/engine/document/entities/lc_textruns.h
    librecad/src/lib/engine/document/entities/lc_textshaper.cpp
    librecad/src/lib/engine/document/entities/lc_textshaper.h
        librecad/src/lib/engine/document/entities/rs_line.cpp
     librecad/src/lib/engine/document/entities/rs_line.h
     librecad/src/lib/engine/document/entities/rs_mtext.cpp
     librecad/src/lib/engine/document/entities/lc_textretainedglyphs.cpp
     librecad/src/lib/engine/document/entities/rs_mtext.h
     librecad/src/lib/engine/document/entities/rs_point.cpp
     librecad/src/lib/engine/document/entities/rs_point.h
     librecad/src/lib/engine/document/entities/rs_polyline.cpp
     librecad/src/lib/engine/document/entities/rs_polyline.h
     librecad/src/lib/engine/document/entities/rs_solid.cpp
     librecad/src/lib/engine/document/entities/rs_solid.h
     librecad/src/lib/engine/document/entities/rs_spline.cpp
     librecad/src/lib/engine/document/entities/rs_splineintersection.cpp
     librecad/src/lib/engine/document/entities/lc_splineevaluation.cpp
     librecad/src/lib/engine/document/entities/lc_splinedetail.h
     librecad/src/lib/engine/document/entities/rs_spline.h
     librecad/src/lib/engine/document/entities/rs_text.cpp
     librecad/src/lib/engine/document/entities/rs_text.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_box.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_box.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_circle.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_circle.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_datum.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_datum.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_dot.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_dot.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_headclosed.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_headclosed.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_headclosed2.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_headclosed2.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_headclosed_blank.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_headclosed_blank.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_headopen.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_headopen.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_integral.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_integral.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_none.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_none.h
     librecad/src/lib/engine/document/entities/support/lc_arrow_tick.cpp
     librecad/src/lib/engine/document/entities/support/lc_arrow_tick.h
     librecad/src/lib/engine/document/entities/support/lc_dimarrowblock.cpp
     librecad/src/lib/engine/document/entities/support/lc_dimarrowblock.h
     librecad/src/lib/engine/document/entities/support/lc_dimarrowblockpoly.cpp
     librecad/src/lib/engine/document/entities/support/lc_dimarrowblockpoly.h
     librecad/src/lib/engine/document/fonts/rs_font.cpp
     librecad/src/lib/engine/document/fonts/rs_font.h
     librecad/src/lib/engine/document/fonts/rs_fontchar.h
     librecad/src/lib/engine/document/fonts/rs_fontlist.cpp
     librecad/src/lib/engine/document/fonts/rs_fontlist.h
     librecad/src/lib/engine/document/fonts/lc_opentypefont.cpp
     librecad/src/lib/engine/document/fonts/lc_opentypefont.h
     librecad/src/lib/engine/document/fonts/lc_opentypefont_p.h
     librecad/src/lib/engine/document/fonts/lc_textfontregistry.cpp
     librecad/src/lib/engine/document/fonts/lc_textfontregistry.h
     librecad/src/lib/engine/document/layers/rs_layer.cpp
     librecad/src/lib/engine/document/layers/rs_layer.h
     librecad/src/lib/engine/document/layers/lc_layernames.cpp
     librecad/src/lib/engine/document/layers/rs_layerlist.cpp
     librecad/src/lib/engine/document/lc_symbolnames.h
     librecad/src/lib/engine/document/layers/lc_layernames.h
     librecad/src/lib/engine/document/layers/lc_layerreferences.h
     librecad/src/lib/engine/document/layers/rs_layerlist.h
     librecad/src/lib/engine/document/layers/rs_layerlistlistener.h
     librecad/src/lib/engine/document/lc_filefingerprint.h
     librecad/src/lib/engine/document/lc_graphicvariables.cpp
     librecad/src/lib/engine/document/lc_graphicvariables.h
     librecad/src/lib/engine/document/lc_offsetcurvepublication.cpp
     librecad/src/lib/engine/document/lc_offsetcurvepublication.h
     librecad/src/lib/engine/document/lc_trackedlistener.h
     librecad/src/lib/engine/document/linetypes/lc_linfile.cpp
     librecad/src/lib/engine/document/linetypes/lc_linfile.h
     librecad/src/lib/engine/document/linetypes/lc_linetype.cpp
     librecad/src/lib/engine/document/linetypes/lc_linetype.h
     librecad/src/lib/engine/document/linetypes/lc_linetypelist.cpp
     librecad/src/lib/engine/document/linetypes/lc_linetypelist.h
     librecad/src/lib/engine/document/patterns/rs_pattern.cpp
     librecad/src/lib/engine/document/patterns/rs_pattern.h
     librecad/src/lib/engine/document/patterns/rs_patternlist.cpp
     librecad/src/lib/engine/document/patterns/rs_patternlist.h
     librecad/src/lib/engine/document/rs_document.cpp
     librecad/src/lib/engine/document/rs_document.h
     librecad/src/lib/engine/document/rs_graphic.cpp
     librecad/src/lib/engine/document/rs_graphic.h
     librecad/src/lib/engine/document/selection/lc_selectedset.cpp
     librecad/src/lib/engine/document/selection/lc_selectedset.h
     librecad/src/lib/engine/document/selection/lc_selectedsetlistener.h
     librecad/src/lib/engine/document/textstyles/lc_textstyle.cpp
     librecad/src/lib/engine/document/textstyles/lc_textstyle.h
     librecad/src/lib/engine/document/textstyles/lc_textstylelist.cpp
     librecad/src/lib/engine/document/textstyles/lc_textstylelist.h
     librecad/src/lib/engine/document/ucs/lc_ucs.cpp
     librecad/src/lib/engine/document/ucs/lc_ucs.h
     librecad/src/lib/engine/document/ucs/lc_ucslist.cpp
     librecad/src/lib/engine/document/ucs/lc_ucslist.h
     librecad/src/lib/engine/document/variables/rs_variable.h
     librecad/src/lib/engine/document/variables/rs_variabledict.cpp
     librecad/src/lib/engine/document/variables/rs_variabledict.h
     librecad/src/lib/engine/document/views/lc_view.cpp
     librecad/src/lib/engine/document/views/lc_view.h
     librecad/src/lib/engine/document/views/lc_viewslist.cpp
     librecad/src/lib/engine/document/views/lc_viewslist.h
     librecad/src/lib/engine/lc_colornumbers.cpp
     librecad/src/lib/engine/lc_colornumbers.h
     librecad/src/lib/engine/lc_defaults.h
     librecad/src/lib/engine/lc_drawable.h
     librecad/src/lib/engine/lc_linetypenames.cpp
     librecad/src/lib/engine/lc_linetypenames.h
     librecad/src/lib/engine/overlays/angles_base/lc_overlayanglesbasemark.cpp
     librecad/src/lib/engine/overlays/angles_base/lc_overlayanglesbasemark.h
     librecad/src/lib/engine/overlays/crosshair/lc_crosshair.cpp
     librecad/src/lib/engine/overlays/highlight/lc_highlight.cpp
     librecad/src/lib/engine/overlays/info_cursor/lc_cursoroverlayinfo.cpp
     librecad/src/lib/engine/overlays/info_cursor/lc_cursoroverlayinfo.h
     librecad/src/lib/engine/overlays/lc_overlayentitiescontainer.cpp
     librecad/src/lib/engine/overlays/lc_overlayentitiescontainer.h
     librecad/src/lib/engine/overlays/lc_overlayentity.cpp
     librecad/src/lib/engine/overlays/lc_overlayentity.h
     librecad/src/lib/engine/overlays/lc_overlaysmanager.cpp
     librecad/src/lib/engine/overlays/lc_overlaysmanager.h
     librecad/src/lib/engine/overlays/overlay_box/rs_overlaybox.cpp
     librecad/src/lib/engine/overlays/overlay_box/rs_overlaybox.h
     librecad/src/lib/engine/overlays/preview/rs_preview.cpp
     librecad/src/lib/engine/overlays/preview/rs_preview.h
     librecad/src/lib/engine/overlays/references/lc_refarc.cpp
     librecad/src/lib/engine/overlays/references/lc_refarc.h
     librecad/src/lib/engine/overlays/references/lc_refcircle.cpp
     librecad/src/lib/engine/overlays/references/lc_refcircle.h
     librecad/src/lib/engine/overlays/references/lc_refconstructionline.cpp
     librecad/src/lib/engine/overlays/references/lc_refconstructionline.h
     librecad/src/lib/engine/overlays/references/lc_refellipse.cpp
     librecad/src/lib/engine/overlays/references/lc_refline.cpp
     librecad/src/lib/engine/overlays/references/lc_refline.h
     librecad/src/lib/engine/overlays/references/lc_refpoint.cpp
     librecad/src/lib/engine/overlays/references/lc_refpoint.h
     librecad/src/lib/engine/overlays/rs_overlayline.cpp
     librecad/src/lib/engine/overlays/rs_overlayline.h
     librecad/src/lib/engine/overlays/ucs_mark/lc_overlayrelativezero.cpp
     librecad/src/lib/engine/overlays/ucs_mark/lc_overlayrelativezero.h
     librecad/src/lib/engine/overlays/ucs_mark/lc_overlayucszero.cpp
     librecad/src/lib/engine/overlays/ucs_mark/lc_overlayucszero.h
     librecad/src/lib/engine/overlays/ucs_mark/lc_ucs_mark.cpp
     librecad/src/lib/engine/overlays/ucs_mark/lc_ucs_mark.h
     librecad/src/lib/engine/rs.cpp
     librecad/src/lib/engine/rs.h
     librecad/src/lib/engine/rs_color.cpp
     librecad/src/lib/engine/rs_color.h
     librecad/src/lib/engine/rs_flags.cpp
     librecad/src/lib/engine/rs_flags.h
     librecad/src/lib/engine/rs_pen.cpp
     librecad/src/lib/engine/rs_pen.h
     librecad/src/lib/engine/rs_system.cpp
     librecad/src/lib/engine/rs_system.h
     librecad/src/lib/engine/rs_units.cpp
     librecad/src/lib/engine/rs_units.h
     librecad/src/lib/engine/rs_vector.cpp
     librecad/src/lib/engine/rs_vector.h
     librecad/src/lib/engine/settings/lc_settingsexporter.cpp
     librecad/src/lib/engine/settings/lc_settingsexporter.h
     librecad/src/lib/engine/settings/rs_settings.cpp
     librecad/src/lib/engine/settings/rs_settings.h
     librecad/src/lib/engine/undo/lc_undoablerelzero.cpp
     librecad/src/lib/engine/undo/lc_undoablerelzero.h
     librecad/src/lib/engine/undo/lc_undosection.cpp
     librecad/src/lib/engine/undo/lc_undosection.h
     librecad/src/lib/engine/undo/rs_undo.cpp
     librecad/src/lib/engine/undo/rs_undo.h
     librecad/src/lib/engine/undo/rs_undoable.cpp
     librecad/src/lib/engine/undo/rs_undoable.h
     librecad/src/lib/engine/undo/rs_undocycle.cpp
     librecad/src/lib/engine/undo/rs_undocycle.h
     librecad/src/lib/engine/utils/lc_rectregion.cpp
     librecad/src/lib/engine/utils/lc_rectregion.h
     librecad/src/lib/engine/utils/lc_rtree.cpp
     librecad/src/lib/engine/utils/lc_rtree.h
     librecad/src/lib/engine/utils/rs_utility.cpp
     librecad/src/lib/engine/utils/rs_utility.h
     librecad/src/lib/fileio/lc_filenameselectionservice.cpp
     librecad/src/lib/fileio/lc_filenameselectionservice.h
     librecad/src/lib/fileio/lc_fileidentity.cpp
     librecad/src/lib/fileio/lc_fileidentity.h
     librecad/src/lib/fileio/rs_fileio.cpp
     librecad/src/lib/fileio/rs_fileio.h
     librecad/src/lib/filters/lc_embeddedtextxdata.cpp
     librecad/src/lib/filters/lc_embeddedtextxdata.h
     librecad/src/lib/filters/lc_embeddedtextmodel.cpp
     librecad/src/lib/filters/lc_embeddedtextmodel.h
     librecad/src/lib/filters/lc_hatchdefinitionlines.cpp
     librecad/src/lib/filters/lc_hatchdefinitionlines.h
     librecad/src/lib/filters/lc_hyperbolaspline.cpp
     librecad/src/lib/filters/lc_hyperbolaspline.h
     librecad/src/lib/filters/lc_offsetcurvecarrier.cpp
     librecad/src/lib/filters/lc_offsetcurvecarrier.h
     librecad/src/lib/filters/lc_offsetimportsession.cpp
     librecad/src/lib/filters/lc_offsetimportsession.h
     librecad/src/lib/filters/lc_offsetcurvexdata.cpp
     librecad/src/lib/filters/lc_offsetcurvexdata.h
        librecad/src/lib/filters/lc_parabolaspline.cpp
    librecad/src/lib/filters/lc_parabolaspline.h
     librecad/src/lib/filters/rs_filtercxf.cpp
     librecad/src/lib/filters/rs_filterdxf1.cpp
     librecad/src/lib/filters/rs_filterdxf1.h
     ${LIBRECAD_DXFRW_FILTER_SOURCES}
     librecad/src/lib/filters/lc_filterdxfrwdetail.h
     librecad/src/lib/filters/lc_filterdxfrwdwgobjectrecords.h
     librecad/src/lib/filters/lc_filterdxfrwdwgobjectwriter.h
     librecad/src/lib/filters/lc_filterdxfrwinsertattribsidecar.h
     librecad/src/lib/filters/rs_filterdxfrw.h
     librecad/src/lib/filters/rs_filterinterface.h
     librecad/src/lib/filters/rs_filterjww.cpp
     librecad/src/lib/filters/rs_filterjww.h
     librecad/src/lib/filters/rs_filterlff.cpp
     librecad/src/lib/filters/rs_filterlff.h
     librecad/src/lib/filters/rs_filtershp.cpp
     librecad/src/lib/filters/rs_filtershp.h
     librecad/src/lib/generators/image/lc_imageexporter.cpp
     librecad/src/lib/generators/image/lc_imageexporter.h
     librecad/src/lib/generators/layers/lc_layersexporter.cpp
     librecad/src/lib/generators/layers/lc_layersexporter.h
     librecad/src/lib/generators/makercamsvg/lc_makercamsvg.cpp
     librecad/src/lib/generators/makercamsvg/lc_makercamsvg.h
     librecad/src/lib/generators/makercamsvg/lc_xmlwriterinterface.h
     librecad/src/lib/generators/makercamsvg/lc_xmlwriterqxmlstreamwriter.cpp
     librecad/src/lib/generators/makercamsvg/lc_xmlwriterqxmlstreamwriter.h
     librecad/src/lib/gui/grid/lc_gridsystem.cpp
     librecad/src/lib/gui/grid/lc_gridsystem.h
     librecad/src/lib/gui/grid/lc_isometricgrid.cpp
     librecad/src/lib/gui/grid/lc_lattice.cpp
     librecad/src/lib/gui/grid/lc_lattice.h
     librecad/src/lib/gui/grid/lc_orthogonalgrid.cpp
     librecad/src/lib/gui/grid/lc_orthogonalgrid.h
     librecad/src/lib/gui/grid/rs_grid.cpp
     librecad/src/lib/gui/grid/rs_grid.h
     librecad/src/lib/gui/lc_coordinates_mapper.cpp
     librecad/src/lib/gui/lc_coordinates_mapper.h
     librecad/src/lib/gui/lc_coordinates_parser.cpp
     librecad/src/lib/gui/lc_coordinates_parser.h
     librecad/src/lib/gui/lc_eventhandler.cpp
     librecad/src/lib/gui/lc_eventhandler.h
     librecad/src/lib/gui/lc_graphicviewport.cpp
     librecad/src/lib/gui/lc_graphicviewport.h
     librecad/src/lib/gui/lc_graphicviewportlistener.h
     librecad/src/lib/gui/lc_latecompletionrequestor.h
     librecad/src/lib/gui/lc_scrollmodel.cpp
     librecad/src/lib/gui/lc_scrollmodel.h
     librecad/src/lib/gui/lc_viewmath.h
     librecad/src/lib/gui/render/headless/lc_printviewportrenderer.cpp
     librecad/src/lib/gui/render/headless/lc_printviewportrenderer.h
     librecad/src/lib/gui/render/lc_graphicviewportrenderer.cpp
     librecad/src/lib/gui/render/lc_graphicviewportrenderer.h
     librecad/src/lib/gui/render/rs_painter.cpp
     librecad/src/lib/gui/render/rs_painter.h
     librecad/src/lib/gui/render/widget/lc_graphicviewrenderer.cpp
     librecad/src/lib/gui/render/widget/lc_graphicviewrenderer.h
     librecad/src/lib/gui/render/widget/lc_printpreviewviewrenderer.cpp
     librecad/src/lib/gui/render/widget/lc_printpreviewviewrenderer.h
     librecad/src/lib/gui/render/widget/lc_widgetviewportrenderer.cpp
     librecad/src/lib/gui/render/widget/lc_widgetviewportrenderer.h
     librecad/src/lib/gui/rs_commandevent.h
     librecad/src/lib/gui/rs_coordinateevent.h
     librecad/src/lib/gui/rs_dialogfactory.cpp
     librecad/src/lib/gui/rs_dialogfactory.h
     librecad/src/lib/gui/rs_dialogfactoryinterface.h
     librecad/src/lib/gui/lc_hatchdensitytext.cpp
     librecad/src/lib/gui/lc_hatchdensitytext.h
     librecad/src/lib/gui/rs_graphicview.cpp
     librecad/src/lib/gui/rs_graphicview.h
     librecad/src/lib/gui/rs_linetypepattern.cpp
     librecad/src/lib/gui/rs_linetypepattern.h
     librecad/src/lib/gui/rs_mainwindowinterface.h
     librecad/src/lib/information/rs_infoarea.cpp
     librecad/src/lib/information/rs_infoarea.h
     librecad/src/lib/information/rs_information.cpp
     librecad/src/lib/information/rs_information.h
     librecad/src/lib/information/rs_locale.cpp
     librecad/src/lib/information/rs_locale.h
     librecad/src/lib/math/lc_convert.cpp
     librecad/src/lib/math/lc_convert.h
     librecad/src/lib/math/lc_formatter.cpp
     librecad/src/lib/math/lc_formatter.h
     librecad/src/lib/math/lc_linemath.cpp
     librecad/src/lib/math/lc_linemath.h
     librecad/src/lib/math/lc_archparser.cpp
     librecad/src/lib/math/lc_archparser.h
     librecad/src/lib/math/lc_interval.h
     librecad/src/lib/math/lc_quadratic.cpp
     librecad/src/lib/math/lc_quadratic.h
     librecad/src/lib/math/lc_quadraticutils.cpp
     librecad/src/lib/math/lc_quadraticutils.h
     librecad/src/lib/math/rs_math.cpp
     librecad/src/lib/math/rs_math.h
     librecad/src/lib/modification/lc_align.cpp
     librecad/src/lib/modification/lc_align.h
     librecad/src/lib/modification/lc_copyutils.cpp
     librecad/src/lib/modification/lc_copyutils.h
     librecad/src/lib/modification/lc_division.cpp
     librecad/src/lib/modification/lc_division.h
     librecad/src/lib/modification/lc_offsetcachetrim.cpp
     librecad/src/lib/modification/lc_offsetbatchpreparation.cpp
     librecad/src/lib/modification/lc_storedcachetrim.cpp
     librecad/src/lib/modification/lc_offsetcachetrim.h
     librecad/src/lib/modification/lc_offsetcachetrimcurves.h
     librecad/src/lib/modification/lc_offsetpreviewsnapshot.h
     librecad/src/lib/modification/lc_offsetbatchpreparation.h
     librecad/src/lib/modification/lc_curvesplit.cpp
     librecad/src/lib/modification/lc_curvesplit.h
     librecad/src/lib/modification/lc_trimbatch.cpp
     librecad/src/lib/modification/lc_trimbatch.h
     librecad/src/lib/modification/rs_modification.cpp
     librecad/src/lib/modification/rs_modification.h
     librecad/src/lib/printing/lc_printing.cpp
     librecad/src/lib/printing/lc_printing.h
     librecad/src/lib/scripting/rs_python.cpp
     librecad/src/lib/scripting/rs_python.h
     librecad/src/lib/scripting/rs_python_wrappers.cpp
     librecad/src/lib/scripting/rs_python_wrappers.h
     librecad/src/lib/scripting/rs_script.cpp
     librecad/src/lib/scripting/rs_script.h
     librecad/src/lib/scripting/rs_scriptlist.cpp
     librecad/src/lib/scripting/rs_scriptlist.h
     librecad/src/lib/scripting/rs_simplepython.cpp
     librecad/src/lib/scripting/rs_simplepython.h
     librecad/src/lib/selection/lc_selectionpredicate.cpp
     librecad/src/lib/selection/lc_selectionpredicate.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_arc.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_arc.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_base.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_circle.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_circle.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimaligned.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimaligned.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimangular.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimangular.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimarc.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimarc.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimbase.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimdiametric.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimdiametric.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimlinear.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimlinear.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimordinate.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimordinate.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimradial.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_dimradial.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_ellipse.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_ellipse.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_hatch.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_hatch.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_hyperbola.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_hyperbola.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_image.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_image.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_insert.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_insert.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_leader.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_leader.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_line.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_line.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_mtext.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_mtext.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_multiple.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_multiple.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_parabola.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_parabola.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_point.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_point.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_polyline.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_polyline.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_spline.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_spline.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_offsetcurve.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_offsetcurve.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_splinepoints.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_splinepoints.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_text.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_text.h
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_tolerance.cpp
     librecad/src/lib/selection/metaentity/entities/lc_matchdescriptor_tolerance.h
     librecad/src/lib/selection/metaentity/lc_entitymatchdescriptor.h
     librecad/src/lib/selection/metaentity/lc_entitymatchdescriptorsregistry.cpp
     librecad/src/lib/selection/metaentity/lc_entitymatchdescriptorsregistry.h
     librecad/src/lib/selection/metaentity/lc_entitymatcher.h
     librecad/src/lib/selection/metaentity/lc_propertymatcher.h
     librecad/src/lib/selection/metaentity/lc_propertymatchertypes.cpp
     librecad/src/lib/selection/metaentity/lc_propertymatchertypes.h
     librecad/src/lib/selection/metaentity/lc_propertymatchtypedescriptor.h
     librecad/src/lib/selection/metaentity/lc_typedentitymatcher.h
     librecad/src/lib/selection/metaentity/lc_vectorentitymatcher.h
     librecad/src/lib/selection/metaentity/lc_vectorlistentitymatcher.h
     librecad/src/lib/selection/rs_selection.cpp
     librecad/src/lib/selection/rs_selection.h
     librecad/src/main/doc_plugin_interface.cpp
     librecad/src/main/doc_plugin_interface.h
     librecad/src/main/lc_application.cpp
     librecad/src/main/lc_application.h
     librecad/src/main/lc_crash_handler.cpp
     librecad/src/main/lc_crash_handler.h
     librecad/src/main/lc_release_label.cpp
     librecad/src/main/qc_dialogfactory.cpp
     librecad/src/main/qc_dialogfactory.h
     librecad/src/plugins/document_interface.h
     librecad/src/plugins/intern/qc_actiongetent.cpp
     librecad/src/plugins/intern/qc_actiongetent.h
     librecad/src/plugins/intern/qc_actiongetpoint.cpp
     librecad/src/plugins/intern/qc_actiongetpoint.h
     librecad/src/plugins/intern/qc_actiongetselect.cpp
     librecad/src/plugins/intern/qc_actiongetselect.h
     librecad/src/plugins/lc_plugininvoker.cpp
     librecad/src/plugins/lc_plugininvoker.h
     librecad/src/plugins/qc_plugininterface.h
     librecad/src/ui/action_options/circle/lc_circle_by_arc_options_widget.cpp
     librecad/src/ui/action_options/circle/lc_circle_center_radius_options_widget.cpp
     librecad/src/ui/action_options/circle/lc_circle_center_radius_options_widget.h
     librecad/src/ui/action_options/circle/lc_circle_tangental_2_entities_radius_options_widget.cpp
     librecad/src/ui/action_options/circle/lc_circle_tangental_2_entities_radius_options_widget.h
     librecad/src/ui/action_options/curve/lc_arc_2points_options_widget.cpp
     librecad/src/ui/action_options/curve/lc_arc_2points_options_widget.h
     librecad/src/ui/action_options/curve/lc_ellipse_arc_options_widget.cpp
     librecad/src/ui/action_options/curve/lc_arc_center_point_param_options_widget.cpp
     librecad/src/ui/action_options/curve/lc_arc_center_point_param_options_widget.h
     librecad/src/ui/action_options/curve/lc_arc_tangential_options_widget.cpp
     librecad/src/ui/action_options/curve/lc_arc_tangential_options_widget.h
     librecad/src/ui/action_options/dimensions/qg_dimoptions.cpp
     librecad/src/ui/action_options/dimensions/qg_dimoptions.h
     librecad/src/ui/action_options/edit/lc_paste_transform_options_widget.cpp
     librecad/src/ui/action_options/ellipse/lc_ellipse_1point_options_widget.cpp
     librecad/src/ui/action_options/ellipse/lc_ellipse_1point_options_widget.h
     librecad/src/ui/action_options/image/lc_image_options_widget.cpp
     librecad/src/ui/action_options/image/lc_image_options_widget.h
     librecad/src/ui/action_options/info/lc_info_dist_point_to_entity_options_widget.cpp
     librecad/src/ui/action_options/insert/lc_block_insert_options_widget.cpp
     librecad/src/ui/action_options/insert/lc_block_insert_options_widget.h
     librecad/src/ui/action_options/insert/lc_block_library_insert_options_widget.cpp
     librecad/src/ui/action_options/insert/lc_block_library_insert_options_widget.h
     librecad/src/ui/action_options/lc_action_options_manager.cpp
     librecad/src/ui/action_options/lc_action_options_manager.h
     librecad/src/lib/actions/options/lc_action_options_widget.cpp
     librecad/src/lib/actions/options/lc_action_options_widget.h
     librecad/src/ui/action_options/line/lc_line_angle_rel_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_from_point_to_line_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_snake_options_widget.cpp
     librecad/src/ui/action_options/line/lc_slice_divide_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_radiant_options_widget.h
     librecad/src/ui/action_options/line/lc_line_radiant_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_angle_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_angle_options_widget.h
     librecad/src/ui/action_options/line/lc_line_bisector_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_bisector_options_widget.h
     librecad/src/ui/action_options/line/lc_line_snake_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_snake_options_widget.h
     librecad/src/ui/action_options/line/lc_line_parallel_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_parallel_options_widget.h
     librecad/src/ui/action_options/line/lc_line_parallel_through_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_parallel_through_options_widget.h
     librecad/src/ui/action_options/line/lc_line_rel_angle_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_rel_angle_options_widget.h
     librecad/src/ui/action_options/misc/lc_center_mark_options_widget.cpp
     librecad/src/ui/action_options/misc/lc_draw_bounding_box_options_widget.cpp
     librecad/src/ui/action_options/misc/lc_draw_bounding_box_options_widget.h
     librecad/src/ui/action_options/misc/lc_center_line_options_widget.cpp
     librecad/src/ui/action_options/misc/lc_center_line_options_widget.h
     librecad/src/ui/action_options/modify/lc_duplicate_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_line_join_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_align_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_align_options_widget.h
     librecad/src/ui/action_options/modify/lc_align_ref_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_align_ref_options_widget.h
     librecad/src/ui/action_options/modify/lc_break_divide_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_break_divide_options_widget.h
     librecad/src/ui/action_options/modify/lc_line_gap_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_line_gap_options_widget.h
     librecad/src/ui/action_options/modify/lc_mirror_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_rotate_options_widget.h
     librecad/src/ui/action_options/modify/lc_rotate_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_scale_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_scale_options_widget.h
     librecad/src/ui/action_options/modify/lc_stretch_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_stretch_options_widget.h
     librecad/src/ui/action_options/modify/lc_move_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_move_options_widget.h
     librecad/src/ui/action_options/modify/lc_rotate_2_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_rotate_2_options_widget.h
     librecad/src/ui/action_options/modify/lc_bevel_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_bevel_options_widget.h
     librecad/src/ui/action_options/modify/lc_offset_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_offset_options_widget.h
     librecad/src/ui/action_options/modify/lc_move_rotate_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_move_rotate_options_widget.h
     librecad/src/ui/action_options/modify/lc_round_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_round_options_widget.h
     librecad/src/ui/action_options/modify/lc_trim_amount_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_trim_amount_options_widget.h
     librecad/src/ui/action_options/other/lc_ucs_create_options_widget.cpp
     librecad/src/ui/action_options/other/lc_ucs_create_options_widget.h
     librecad/src/ui/action_options/point/lc_points_line_options_widget.cpp
     librecad/src/ui/action_options/point/lc_points_line_options_widget.h
     librecad/src/ui/action_options/edit/lc_paste_to_points_options_widget.cpp
     librecad/src/ui/action_options/edit/lc_paste_to_points_options_widget.h
     librecad/src/ui/action_options/point/lc_points_lattice_options_widget.cpp
     librecad/src/ui/action_options/point/lc_points_lattice_options_widget.h
     librecad/src/ui/action_options/polygon/lc_star_options_widget.cpp
     librecad/src/ui/action_options/polygon/lc_polygon_options_widget.cpp
     librecad/src/ui/action_options/polygon/lc_polygon_options_widget.h
     librecad/src/ui/action_options/polyline/lc_polyline_equidistant_options_widget.cpp
     librecad/src/ui/action_options/polyline/lc_polyline_equidistant_options_widget.h
     librecad/src/ui/action_options/polyline/lc_polyline_options_widget.cpp
     librecad/src/ui/action_options/polyline/lc_polyline_options_widget.h
     librecad/src/ui/action_options/print_preview/lc_print_preview_options_widget.cpp
     librecad/src/ui/action_options/print_preview/lc_print_preview_options_widget.h
     librecad/src/ui/action_options/rect/lc_rectangle_1point_options_widget.cpp
     librecad/src/ui/action_options/rect/lc_rectangle_2points_options_widget.cpp
     librecad/src/ui/action_options/rect/lc_rectangle_2points_options_widget.h
     librecad/src/ui/action_options/rect/lc_rectangle_3points_options_widget.cpp
     librecad/src/ui/action_options/selection/lc_selectwindowoptions.cpp
     librecad/src/ui/action_options/selection/lc_selectwindowoptions.h
     librecad/src/ui/action_options/snap/qg_snapdistoptions.cpp
     librecad/src/ui/action_options/snap/qg_snapdistoptions.h
     librecad/src/ui/action_options/snap/qg_snapmiddleoptions.cpp
     librecad/src/ui/action_options/snap/qg_snapmiddleoptions.h
     librecad/src/ui/action_options/spline/lc_spline_explode_options_widget.cpp
     librecad/src/ui/action_options/spline/lc_spline_explode_options_widget.h
     librecad/src/ui/action_options/spline/lc_spline_from_polyline_options_widget.cpp
     librecad/src/ui/action_options/spline/lc_spline_from_polyline_options_widget.h
     librecad/src/ui/action_options/spline/lc_spline_options_widget.cpp
     librecad/src/ui/action_options/spline/lc_spline_options_widget.h
     librecad/src/ui/action_options/text/lc_m_text_options_widget.cpp
     librecad/src/ui/action_options/text/lc_m_text_options_widget.h
     librecad/src/ui/action_options/text/lc_text_options_widget.cpp
     librecad/src/ui/action_options/text/lc_text_options_widget.h
     librecad/src/ui/actions/lc_action.h
     librecad/src/ui/actions/lc_action.cpp
     librecad/src/ui/actions/lc_actionfactorybase.h
     librecad/src/ui/actions/lc_actionfactorybase.cpp
     librecad/src/ui/actions/lc_actiongroup.h
     librecad/src/ui/actions/lc_actiongroup.cpp
     librecad/src/ui/actions/lc_actiongroupmanager.h
     librecad/src/ui/actions/lc_actiongroupmanager.cpp
     librecad/src/ui/actions/lc_shortcutinfo.h
     librecad/src/ui/actions/lc_shortcutinfo.cpp
     librecad/src/ui/actions/lc_shortcuts_manager.h
     librecad/src/ui/actions/lc_shortcuts_manager.cpp
     librecad/src/ui/actions/lc_shortcutsstorage.h
     librecad/src/ui/actions/lc_shortcutsstorage.cpp
     librecad/src/ui/components/comboboxes/comboboxoption.cpp
     librecad/src/ui/components/comboboxes/comboboxoption.h
     librecad/src/ui/components/comboboxes/qg_colorbox.cpp
     librecad/src/ui/components/comboboxes/qg_colorbox.h
     librecad/src/ui/components/comboboxes/qg_fontbox.cpp
     librecad/src/ui/components/comboboxes/qg_fontbox.h
     librecad/src/ui/components/comboboxes/qg_layerbox.cpp
     librecad/src/ui/components/comboboxes/qg_layerbox.h
     librecad/src/ui/components/comboboxes/qg_linetypebox.cpp
     librecad/src/ui/components/comboboxes/qg_linetypebox.h
     librecad/src/ui/components/comboboxes/qg_patternbox.cpp
     librecad/src/ui/components/comboboxes/qg_patternbox.h
     librecad/src/ui/components/comboboxes/qg_widthbox.cpp
     librecad/src/ui/components/comboboxes/qg_widthbox.h
     librecad/src/ui/components/containers/lc_optionswidgetsholder.cpp
     librecad/src/ui/components/containers/lc_optionswidgetsholder.h
     librecad/src/ui/components/containers/lc_snapoptionswidgetsholder.cpp
     librecad/src/ui/components/containers/lc_snapoptionswidgetsholder.h
     librecad/src/ui/components/creators/actionlist.cpp
     librecad/src/ui/components/creators/actionlist.h
     librecad/src/ui/components/creators/lc_creatorinvoker.cpp
     librecad/src/ui/components/creators/lc_creatorinvoker.h
     librecad/src/ui/components/creators/lc_menuactivator.cpp
     librecad/src/ui/components/creators/lc_menuactivator.h
     librecad/src/ui/components/layouts/lc_flexlayout.cpp
     librecad/src/ui/components/layouts/lc_flexlayout.h
     librecad/src/ui/components/lc_plaintextedit.h
     librecad/src/ui/components/lc_textedit.h
     librecad/src/ui/components/lc_textedit.cpp
     librecad/src/ui/components/pen/qg_widgetpen.cpp
     librecad/src/ui/components/pen/qg_widgetpen.h
     librecad/src/ui/components/relative_position_assistant/lc_relative_position_editing_widget.h
     librecad/src/ui/components/relative_position_assistant/lc_relative_position_editing_widget.cpp
     librecad/src/ui/components/qg_scrollbar.cpp
     librecad/src/ui/components/qg_scrollbar.h
     librecad/src/ui/components/status_bar/lc_anglesbasiswidget.cpp
     librecad/src/ui/components/status_bar/lc_anglesbasiswidget.h
     librecad/src/ui/components/status_bar/lc_qtstatusbarmanager.cpp
     librecad/src/ui/components/status_bar/lc_qtstatusbarmanager.h
     librecad/src/ui/components/status_bar/lc_relzerocoordinateswidget.cpp
     librecad/src/ui/components/status_bar/lc_relzerocoordinateswidget.h
     librecad/src/ui/components/status_bar/lc_ucsstatewidget.cpp
     librecad/src/ui/components/status_bar/lc_ucsstatewidget.h
     librecad/src/ui/components/status_bar/qg_activelayername.cpp
     librecad/src/ui/components/status_bar/qg_activelayername.h
     librecad/src/ui/components/status_bar/qg_coordinatewidget.cpp
     librecad/src/ui/components/status_bar/qg_coordinatewidget.h
     librecad/src/ui/components/status_bar/qg_mousewidget.cpp
     librecad/src/ui/components/status_bar/qg_mousewidget.h
     librecad/src/ui/components/status_bar/qg_selectionwidget.cpp
     librecad/src/ui/components/status_bar/qg_selectionwidget.h
     librecad/src/ui/components/status_bar/twostackedlabels.cpp
     librecad/src/ui/components/status_bar/twostackedlabels.h
     librecad/src/ui/components/textfileviewer.cpp
     librecad/src/ui/components/textfileviewer.h
     librecad/src/ui/components/toolbars/qg_pentoolbar.cpp
     librecad/src/ui/components/toolbars/qg_pentoolbar.h
     librecad/src/ui/components/toolbars/qg_snaptoolbar.cpp
     librecad/src/ui/components/toolbars/qg_snaptoolbar.h
     librecad/src/ui/components/utils/lc_entitymetauiutils.cpp
     librecad/src/ui/components/utils/lc_entitymetauiutils.h
     librecad/src/ui/components/utils/lc_busycursorguard.h
     librecad/src/ui/components/utils/lc_offsetcurveui.cpp
     librecad/src/ui/components/utils/lc_offsetcurveui.h
     librecad/src/ui/components/utils/lc_offsetcurveeditsnapshot.cpp
     librecad/src/ui/components/utils/lc_offsetcurveeditsnapshot.h
     librecad/src/ui/components/utils/lc_offsetcurvefinalinput.h
     librecad/src/ui/components/utils/lc_guarded_signals_blocker.h
     librecad/src/ui/components/utils/lc_item_info.h
     librecad/src/ui/components/utils/lc_mouse_tracking_table_view.cpp
     librecad/src/ui/components/utils/lc_mouse_tracking_table_view.h
     librecad/src/ui/components/utils/lc_tableitem_delegate_base.cpp
     librecad/src/ui/components/utils/lc_tableitem_delegate_base.h
     librecad/src/ui/dialogs/actions/qg_layerdialog.cpp
     librecad/src/ui/dialogs/actions/qg_layerdialog.h
     librecad/src/ui/dialogs/actions/quick_selection/lc_dlgquickselection.cpp
     librecad/src/ui/dialogs/actions/quick_selection/lc_dlgquickselection.h
     librecad/src/ui/dialogs/creators/lc_dlg_menu_assigner.cpp
     librecad/src/ui/dialogs/creators/lc_dlg_menu_assigner.h
     librecad/src/ui/dialogs/creators/lc_dlg_new_widget.cpp
     librecad/src/ui/dialogs/creators/lc_dlg_new_widget.h
     librecad/src/ui/dialogs/creators/lc_dlg_widget_creator.cpp
     librecad/src/ui/dialogs/creators/lc_dlg_widget_creator.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_arc.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_arc.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_circle.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_circle.h
     librecad/src/ui/dialogs/entity/lc_dlg_dimension.cpp
     librecad/src/ui/dialogs/entity/lc_dlg_dimension.h
     librecad/src/ui/dialogs/entity/lc_dlg_entityproperties.cpp
     librecad/src/ui/dialogs/entity/lc_dlg_entityproperties.h
     librecad/src/ui/dialogs/entity/lc_dlg_tolerance.cpp
     librecad/src/ui/dialogs/entity/lc_dlg_tolerance.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_ellipse.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_ellipse.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_offsetcurve.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_offsetcurve.h
    librecad/src/ui/dialogs/entity/lc_hatchpropertieseditingwidget.cpp
    librecad/src/ui/dialogs/entity/lc_hatchpropertieseditingwidget.h
     librecad/src/ui/dialogs/entity/lc_mtextpropertieseditingwidget.cpp
    librecad/src/ui/dialogs/entity/lc_mtextpropertieseditingwidget.h
    librecad/src/ui/dialogs/entity/lc_textpropertieseditingwidget.cpp
    librecad/src/ui/dialogs/entity/lc_textpropertieseditingwidget.h
     librecad/src/ui/dialogs/entity/lc_entitypropertiesdlg.cpp
     librecad/src/ui/dialogs/entity/lc_entitypropertiesdlg.h
     librecad/src/ui/dialogs/entity/lc_entitypropertieseditor.cpp
     librecad/src/ui/dialogs/entity/lc_entitypropertieseditor.h
     librecad/src/ui/dialogs/entity/lc_entitypropertieseditorsupport.cpp
     librecad/src/ui/dialogs/entity/lc_entitypropertieseditorsupport.h
     librecad/src/ui/dialogs/entity/lc_entitypropertieseditorwidget.cpp
     librecad/src/ui/dialogs/entity/lc_entitypropertieseditorwidget.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_hyperbola.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_hyperbola.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_image.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_image.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_insert.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_insert.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_line.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_line.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_parabola.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_parabola.h
     librecad/src/ui/dialogs/entity/lc_pointpickbutton.cpp
     librecad/src/ui/dialogs/entity/lc_pointpickbutton.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_point.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_point.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_polyline.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_polyline.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_splinepoints.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_splinepoints.h
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.cpp
     librecad/src/ui/dialogs/entity/lc_propertieseditingwidget_spline.h
     librecad/src/ui/dialogs/entity/qg_blockdialog.cpp
     librecad/src/ui/dialogs/entity/qg_blockdialog.h
     librecad/src/ui/dialogs/entity/qg_dimensionlabeleditor.cpp
     librecad/src/ui/dialogs/entity/qg_dimensionlabeleditor.h
     librecad/src/ui/dialogs/entity/qg_dlg_attributes.cpp
     librecad/src/ui/dialogs/entity/qg_dlg_attributes.h
     librecad/src/ui/dialogs/entity/qg_dlg_hatch.cpp
     librecad/src/ui/dialogs/entity/qg_dlg_hatch.h
     librecad/src/ui/dialogs/entity/qg_dlg_mtext.cpp
     librecad/src/ui/dialogs/entity/qg_dlg_mtext.h
     librecad/src/ui/dialogs/entity/qg_dlg_text.cpp
     librecad/src/ui/dialogs/entity/qg_dlg_text.h
     librecad/src/ui/dialogs/file/export/image/lc_exporttoimageservice.cpp
     librecad/src/ui/dialogs/file/export/image/lc_exporttoimageservice.h
     librecad/src/ui/dialogs/file/export/image/qg_dlgimageoptions.cpp
     librecad/src/ui/dialogs/file/export/image/qg_dlgimageoptions.h
     librecad/src/ui/dialogs/file/export/layers/lc_exportlayersdialogservice.cpp
     librecad/src/ui/dialogs/file/export/layers/lc_exportlayersdialogservice.h
     librecad/src/ui/dialogs/file/export/layers/lc_filedialogservice.cpp
     librecad/src/ui/dialogs/file/export/layers/lc_filedialogservice.h
     librecad/src/ui/dialogs/file/export/layers/lc_layerexportoptions.cpp
     librecad/src/ui/dialogs/file/export/layers/lc_layerexportoptions.h
     librecad/src/ui/dialogs/file/export/makercam/qg_dlgoptionsmakercam.cpp
     librecad/src/ui/dialogs/file/export/makercam/qg_dlgoptionsmakercam.h
     librecad/src/ui/dialogs/file/qg_filedialog.cpp
     librecad/src/ui/dialogs/file/qg_filedialog.h
     librecad/src/ui/dialogs/lc_dialog.cpp
     librecad/src/ui/dialogs/lc_dialog.h
     librecad/src/ui/dialogs/lc_fieldclickselection.cpp
     librecad/src/ui/dialogs/lc_fieldclickselection.h
     librecad/src/ui/dialogs/lc_inputtextdialog.cpp
     librecad/src/ui/dialogs/lc_inputtextdialog.h
     librecad/src/ui/dialogs/main/lc_dlgabout.cpp
     librecad/src/ui/dialogs/main/lc_dlgnewversionavailable.cpp
     librecad/src/ui/dialogs/main/lc_dlgnewversionavailable.h
     librecad/src/ui/dialogs/main/qg_exitdialog.cpp
     librecad/src/ui/dialogs/main/qg_exitdialog.h
     librecad/src/ui/dialogs/qg_dialogfactory.cpp
     librecad/src/ui/dialogs/qg_dialogfactory.h
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/lc_dlgdimstylemanager.cpp
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/lc_dlgdimstylemanager.h
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/support/lc_dimstylepreviewgraphicview.cpp
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/support/lc_dimstylepreviewgraphicview.h
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/support/lc_dimstylepreviewpanel.cpp
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/support/lc_dimstylepreviewpanel.h
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/support/lc_tabproxywidget.cpp
     librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/support/lc_tabproxywidget.h
     librecad/src/ui/dialogs/settings/dimstyles/lc_dimstyleitem.cpp
     librecad/src/ui/dialogs/settings/dimstyles/lc_dimstyleslistmodel.cpp
     librecad/src/ui/dialogs/settings/dimstyles/lc_dimstyleslistmodel.h
     librecad/src/ui/dialogs/settings/dimstyles/lc_dimstylestreemodel.cpp
     librecad/src/ui/dialogs/settings/dimstyles/lc_dimstylestreemodel.h
     librecad/src/ui/dialogs/settings/options_device/lc_deviceoptions.cpp
     librecad/src/ui/dialogs/settings/options_device/lc_deviceoptions.h
     librecad/src/ui/dialogs/settings/options_drawing/lc_dimstylesexporter.cpp
     librecad/src/ui/dialogs/settings/options_drawing/lc_dimstylesexporter.h
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlgnewcustomvariable.cpp
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlgnewcustomvariable.h
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlgnewdimstyle.cpp
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlgnewdimstyle.h
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlgloadlinetypes.cpp
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlgloadlinetypes.h
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlglinetypeeditor.cpp
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlglinetypeeditor.h
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlgexportlinetypes.cpp
     librecad/src/ui/dialogs/settings/options_drawing/lc_dlgexportlinetypes.h
     librecad/src/ui/dialogs/settings/options_drawing/lg_dimzerosbox.cpp
     librecad/src/ui/dialogs/settings/options_drawing/lg_dimzerosbox.h
     librecad/src/ui/dialogs/settings/options_drawing/qg_dlgoptionsdrawing.cpp
     librecad/src/ui/dialogs/settings/options_drawing/qg_dlgoptionsdrawing.h
     librecad/src/ui/dialogs/settings/options_general/qg_dlgoptionsgeneral.cpp
     librecad/src/ui/dialogs/settings/options_general/qg_dlgoptionsgeneral.h
     librecad/src/ui/dialogs/settings/options_widget/lc_dlgiconssetup.cpp
     librecad/src/ui/dialogs/settings/options_widget/lc_iconcolorsoptions.cpp
     librecad/src/ui/dialogs/settings/options_widget/lc_iconcolorsoptions.h
     librecad/src/ui/dialogs/settings/options_widget/lc_iconengineshared.cpp
     librecad/src/ui/dialogs/settings/options_widget/lc_widgetoptionsdialog.cpp
     librecad/src/ui/dialogs/settings/options_widget/lc_widgetoptionsdialog.h
     librecad/src/ui/dialogs/settings/shortcuts/lc_actionsshortcutsdialog.cpp
     librecad/src/ui/dialogs/settings/shortcuts/lc_actionsshortcutsdialog.h
     librecad/src/ui/dialogs/settings/shortcuts/lc_shortcutbutton.cpp
     librecad/src/ui/dialogs/settings/shortcuts/lc_shortcutbutton.h
     librecad/src/ui/dialogs/settings/shortcuts/lc_shortcutstreemodel.cpp
     librecad/src/ui/dialogs/settings/shortcuts/lc_shortcutstreemodel.h
     librecad/src/ui/dialogs/settings/shortcuts/lc_shortcutstreeview.cpp
     librecad/src/ui/dialogs/settings/shortcuts/lc_shortcutstreeview.h
     librecad/src/ui/dialogs/settings/shortcuts/lc_shortcuttreeitem.cpp
     librecad/src/ui/dialogs/settings/shortcuts/lc_shortcuttreeitem.h
     librecad/src/ui/dock_widgets/block_widget/qg_blockwidget.cpp
     librecad/src/ui/dock_widgets/block_widget/qg_blockwidget.h
     librecad/src/ui/dock_widgets/cad/lc_caddockwidget.cpp
     librecad/src/ui/dock_widgets/cad/lc_caddockwidget.h
     librecad/src/ui/dock_widgets/command_line/qg_commandedit.cpp
     librecad/src/ui/dock_widgets/command_line/qg_commandedit.h
     librecad/src/ui/dock_widgets/command_line/qg_commandhistory.cpp
     librecad/src/ui/dock_widgets/command_line/qg_commandhistory.h
     librecad/src/ui/dock_widgets/command_line/qg_commandwidget.cpp
     librecad/src/ui/dock_widgets/command_line/qg_commandwidget.h
     librecad/src/ui/dock_widgets/entity_info/lc_quickinfobasedata.cpp
     librecad/src/ui/dock_widgets/entity_info/lc_quickinfoentitydata.cpp
     librecad/src/ui/dock_widgets/entity_info/lc_quickinfopointsdata.cpp
     librecad/src/ui/dock_widgets/entity_info/lc_quickinfopointsdata.h
     librecad/src/ui/dock_widgets/entity_info/lc_quickinfowidget.cpp
     librecad/src/ui/dock_widgets/entity_info/lc_quickinfowidgetoptions.cpp
     librecad/src/ui/dock_widgets/entity_info/lc_quickinfowidgetoptions.h
     librecad/src/ui/dock_widgets/entity_info/lc_quickinfowidgetoptionsdialog.cpp
     librecad/src/ui/dock_widgets/layer_widget/qg_layerwidget.cpp
     librecad/src/ui/dock_widgets/layer_widget/qg_layerwidget.h
     librecad/src/ui/dock_widgets/layers_tree/lc_layerdialog_ex.cpp
     librecad/src/ui/dock_widgets/layers_tree/lc_layerdialog_ex.h
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreeitem.cpp
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreeitem.h
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreemodel.cpp
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreemodel.h
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreemodel_options.cpp
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreeoptionsdialog.cpp
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreeview.cpp
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreeview.h
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreewidget.cpp
     librecad/src/ui/dock_widgets/layers_tree/lc_layertreewidget.h
     librecad/src/ui/dock_widgets/lc_dockwidget.cpp
     librecad/src/ui/dock_widgets/lc_dockwidget.h
     librecad/src/ui/dock_widgets/lc_graphicviewawarewidget.cpp
     librecad/src/ui/dock_widgets/lc_graphicviewawarewidget.h
     librecad/src/ui/dock_widgets/library_widget/qg_librarywidget.cpp
     librecad/src/ui/dock_widgets/library_widget/qg_librarywidget.h
     librecad/src/ui/dock_widgets/pen_palette/lc_peninforegistry.cpp
     librecad/src/ui/dock_widgets/pen_palette/lc_peninforegistry.h
     librecad/src/ui/dock_widgets/pen_palette/lc_penitem.cpp
     librecad/src/ui/dock_widgets/pen_palette/lc_penitem.h
     librecad/src/ui/dock_widgets/pen_palette/lc_penpalettedata.cpp
     librecad/src/ui/dock_widgets/pen_palette/lc_penpalettedata.h
     librecad/src/ui/dock_widgets/pen_palette/lc_penpalettemodel.cpp
     librecad/src/ui/dock_widgets/pen_palette/lc_penpaletteoptions.cpp
     librecad/src/ui/dock_widgets/pen_palette/lc_penpaletteoptionsdialog.cpp
     librecad/src/ui/dock_widgets/pen_palette/lc_penpalettewidget.cpp
     librecad/src/ui/dock_widgets/pen_palette/lc_penpalettewidget.h
     librecad/src/ui/dock_widgets/pen_wizard/colorcombobox.cpp
     librecad/src/ui/dock_widgets/pen_wizard/colorcombobox.h
     librecad/src/ui/dock_widgets/pen_wizard/colorwizard.cpp
     librecad/src/ui/dock_widgets/pen_wizard/colorwizard.h
     librecad/src/ui/dock_widgets/pen_wizard/lc_penwizard.cpp
     librecad/src/ui/dock_widgets/pen_wizard/lc_penwizard.h
     librecad/src/ui/dock_widgets/property_sheet/lc_propertysheetwidget.cpp
     librecad/src/ui/dock_widgets/property_sheet/lc_propertysheetwidget.h
     librecad/src/ui/dock_widgets/property_sheet/lc_propertysheet_widget_options.h
     librecad/src/ui/dock_widgets/property_sheet/lc_propertysheet_widget_options.cpp
     librecad/src/ui/dock_widgets/property_sheet/lc_dlg_propertysheet_widget_options.h
     librecad/src/ui/dock_widgets/property_sheet/lc_dlg_propertysheet_widget_options.cpp
     librecad/src/lib/properties/lc_property.cpp
     librecad/src/lib/properties/lc_property.h
     librecad/src/lib/properties/lc_property_atomic.cpp
     librecad/src/lib/properties/lc_property_atomic.h
     librecad/src/lib/properties/lc_property_container.cpp
     librecad/src/lib/properties/lc_property_container.h
     librecad/src/lib/properties/lc_property_multi.cpp
     librecad/src/lib/properties/lc_property_multi.h
     librecad/src/lib/properties/lc_property_numeric.h
     librecad/src/lib/properties/lc_property_single.h
     librecad/src/lib/properties/lc_property_structbase.h
     librecad/src/lib/properties/lc_property_utils.cpp
     librecad/src/lib/properties/lc_property_utils.h
     librecad/src/lib/properties/lc_property_valuestorage.h
     librecad/src/lib/properties/lc_property_view_descriptor.cpp
     librecad/src/lib/properties/lc_property_view_descriptor.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_inplace_property_editing_controller.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_inplace_property_editing_controller.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_inplace_property_editing_stopper.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_property_editor_button_handler.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_property_editor_handler.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_property_editor_handler_base.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_property_editor_handler_base.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_property_editor_handler_value_typed.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_property_editor_utils.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/edit/lc_property_editor_utils.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_guardedconnectionslist.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_guardedconnectionslist.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_container_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_container_view.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_edit_context.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_edit_context.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_event_context.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_event_context.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_paint_context.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_simple_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_editable.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_editable.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_error.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_error.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_factory.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_factory.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_multiple.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_multiple.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_part.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_part.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_typed.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_typed_compound.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_utils.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_utils.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_with_value.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_with_value.h
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_with_values.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/view/lc_property_view_with_values.h
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_multilinetexteditdialog.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_multilinetexteditdialog.h
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_property_combobox.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_property_combobox.h
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_property_double_spinbox.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_property_double_spinbox.h
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_property_label_with_button.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_property_label_with_button.h
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_property_lineedit_with_button.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/lc_property_lineedit_with_button.h
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/sheet/lc_properties_sheet.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/sheet/lc_properties_sheet.h
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/sheet/lc_properties_sheet_model.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/sheet/lc_properties_sheet_model.h
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/sheet/lc_properties_sheet_panel.cpp
     librecad/src/ui/dock_widgets/property_sheet/lib/widgets/sheet/lc_properties_sheet_panel.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_active_pen.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_active_pen.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_block.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_block.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_document.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_document.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_component.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_grid.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_grid.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_layer.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_layer.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_paper.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_paper.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_ucs.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_ucs.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_units.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_units.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_views.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_views.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_workspace.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_graphic_workspace.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_render_options.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/document/lc_propertiesprovider_render_options.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_indexed_propertiesprovider_base.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_arc.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_arc.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_circle.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_circle.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_aligned.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_aligned.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_angular.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_angular.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_arc.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_arc.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_base.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_base.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_diametric.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_diametric.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_linear.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_linear.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_ordinate.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_ordinate.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_radial.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_dim_radial.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_ellipse.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_ellipse.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_offsetcurve.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_offsetcurve.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/lc_offsetcurvepropertyqueue.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/lc_offsetcurvepropertyqueue.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/lc_offsetcurvepropertybatch.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_hatch.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_hatch.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_hyperbola.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_hyperbola.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_image.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_image.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_insert.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_insert.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_leader.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_leader.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_line.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_line.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_mtext.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_mtext.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_multiple.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_parabola.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_parabola.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_point.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_point.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_polyline.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_polyline.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_spline.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_spline.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_splinepoints.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_splinepoints.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_text.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_text.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_tolerance.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertiesprovider_tolerance.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertyprovider_utils.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/entities/lc_propertyprovider_utils.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/lc_entity_property_containerprovider.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/lc_entity_property_containerprovider.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/lc_entity_type_propertiesprovider.cpp
     librecad/src/ui/dock_widgets/property_sheet/metaentity/lc_entity_type_propertiesprovider.h
     librecad/src/ui/dock_widgets/property_sheet/properties/action/lc_property_action.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/action/lc_property_action.h
     librecad/src/ui/dock_widgets/property_sheet/properties/action/lc_property_action_link_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/action/lc_property_action_link_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/bool/lc_property_bool.h
     librecad/src/ui/dock_widgets/property_sheet/properties/bool/lc_property_bool_checkbox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/bool/lc_property_bool_checkbox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/bool/lc_property_bool_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/bool/lc_property_bool_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/color/lc_property_rscolor.h
     librecad/src/ui/dock_widgets/property_sheet/properties/color/lc_property_rscolor_combobox.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/color/lc_property_rscolor_combobox.h
     librecad/src/ui/dock_widgets/property_sheet/properties/color/lc_property_rscolor_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/color/lc_property_rscolor_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/double/lc_property_double.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/double/lc_property_double.h
     librecad/src/ui/dock_widgets/property_sheet/properties/double/lc_property_double_interactivepick_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/double/lc_property_double_interactivepick_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/double/lc_property_double_spinbox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/double/lc_property_double_spinbox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/double/lc_property_double_line_edit_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/double/lc_property_double_line_edit_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/enum/lc_enum_descriptor.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/enum/lc_enum_descriptor.h
     librecad/src/ui/dock_widgets/property_sheet/properties/enum/lc_enum_value_descriptor.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/enum/lc_enum_value_descriptor.h
     librecad/src/ui/dock_widgets/property_sheet/properties/enum/lc_property_enum.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/enum/lc_property_enum.h
     librecad/src/ui/dock_widgets/property_sheet/properties/enum/lc_property_enum_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/enum/lc_property_enum_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/int/lc_property_int.h
     librecad/src/ui/dock_widgets/property_sheet/properties/int/lc_property_int_list_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/int/lc_property_int_list_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/int/lc_property_int_spinbox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/int/lc_property_int_spinbox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/layer/lc_property_layer.h
     librecad/src/ui/dock_widgets/property_sheet/properties/layer/lc_property_layer_combobox.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/layer/lc_property_layer_combobox.h
     librecad/src/ui/dock_widgets/property_sheet/properties/layer/lc_property_layer_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/layer/lc_property_layer_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/lc_entitypropertyvaluedelegate.h
     librecad/src/ui/dock_widgets/property_sheet/properties/lc_property_view_registrator.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/lc_property_view_registrator.h
     librecad/src/ui/dock_widgets/property_sheet/properties/linetype/lc_property_linetype.h
     librecad/src/ui/dock_widgets/property_sheet/properties/linetype/lc_property_linetype_value.h
     librecad/src/ui/dock_widgets/property_sheet/properties/linetype/lc_property_linetype_combobox.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/linetype/lc_property_linetype_combobox.h
     librecad/src/ui/dock_widgets/property_sheet/properties/linetype/lc_property_linetype_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/linetype/lc_property_linetype_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/linewidth/lc_property_linewidth.h
     librecad/src/ui/dock_widgets/property_sheet/properties/linewidth/lc_property_linewidth_combobox.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/linewidth/lc_property_linewidth_combobox.h
     librecad/src/ui/dock_widgets/property_sheet/properties/linewidth/lc_property_linewidth_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/linewidth/lc_property_linewidth_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/rect/lc_property_rect.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/rect/lc_property_rect.h
     librecad/src/ui/dock_widgets/property_sheet/properties/rect/lc_property_rect_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/rect/lc_property_rect_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/rsvector/lc_property_rsvector.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/rsvector/lc_property_rsvector.h
     librecad/src/ui/dock_widgets/property_sheet/properties/rsvector/lc_property_rsvector_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/rsvector/lc_property_rsvector_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_file_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_file_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_file_view_handler.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_file_view_handler.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_font_combobox.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_font_combobox.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_font_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_font_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_invalid_view_base.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_invalid_view_base.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_lineedit_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_lineedit_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_list_arrows_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_list_arrows_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_list_arrows_combobox_view_handler.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_list_arrows_combobox_view_handler.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_list_combobox_view.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_list_combobox_view.h
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_list_combobox_view_handler.cpp
     librecad/src/ui/dock_widgets/property_sheet/properties/string/lc_property_qstring_list_combobox_view_handler.h
     librecad/src/ui/dock_widgets/ucs_list/lc_dlgucslistoptions.cpp
     librecad/src/ui/dock_widgets/ucs_list/lc_dlgucslistoptions.h
     librecad/src/ui/dock_widgets/ucs_list/lc_dlgucsproperties.cpp
     librecad/src/ui/dock_widgets/ucs_list/lc_dlgucsproperties.h
     librecad/src/ui/dock_widgets/ucs_list/lc_ucslistbutton.cpp
     librecad/src/ui/dock_widgets/ucs_list/lc_ucslistbutton.h
     librecad/src/ui/dock_widgets/ucs_list/lc_ucslistmodel.cpp
     librecad/src/ui/dock_widgets/ucs_list/lc_ucslistmodel.h
     librecad/src/ui/dock_widgets/ucs_list/lc_ucslistoptions.cpp
     librecad/src/ui/dock_widgets/ucs_list/lc_ucslistoptions.h
     librecad/src/ui/dock_widgets/ucs_list/lc_ucslistwidget.cpp
     librecad/src/ui/dock_widgets/ucs_list/lc_ucslistwidget.h
     librecad/src/ui/dock_widgets/views_list/lc_dlgnamedviewslistoptions.cpp
     librecad/src/ui/dock_widgets/views_list/lc_dlgnamedviewslistoptions.h
     librecad/src/ui/dock_widgets/views_list/lc_namedviewsbutton.cpp
     librecad/src/ui/dock_widgets/views_list/lc_namedviewsbutton.h
     librecad/src/ui/dock_widgets/views_list/lc_namedviewslistoptions.cpp
     librecad/src/ui/dock_widgets/views_list/lc_namedviewslistwidget.cpp
     librecad/src/ui/dock_widgets/views_list/lc_namedviewslistwidget.h
     librecad/src/ui/dock_widgets/views_list/lc_namedviewsmodel.cpp
     librecad/src/ui/dock_widgets/views_list/lc_namedviewsmodel.h
     librecad/src/ui/dock_widgets/workspaces/lc_workspacelistbutton.cpp
     librecad/src/ui/dock_widgets/workspaces/lc_workspacelistbutton.h
     librecad/src/ui/lc_actionhandlerfactory.cpp
     librecad/src/ui/lc_actionhandlerfactory.h
     librecad/src/ui/lc_snapmanager.cpp
     librecad/src/ui/lc_snapmanager.h
     librecad/src/ui/lc_uiutils.cpp
     librecad/src/ui/lc_uiutils.h
     librecad/src/ui/main/fontviewer/lc_fontfileviewer.cpp
     librecad/src/ui/main/fontviewer/lc_fontfileviewer.h
     librecad/src/ui/main/init/lc_actionfactory.cpp
     librecad/src/ui/main/init/lc_actionfactory.h
     librecad/src/ui/main/init/lc_applicationwindowinitializer.cpp
     librecad/src/ui/main/init/lc_applicationwindowinitializer.h
     librecad/src/ui/main/init/lc_menufactory.cpp
     librecad/src/ui/main/init/lc_menufactory.h
     librecad/src/ui/main/init/lc_menufactory_base.cpp
     librecad/src/ui/main/init/lc_menufactory_base.h
     librecad/src/ui/main/init/lc_menufactory_graphicview.cpp
     librecad/src/ui/main/init/lc_menufactory_graphicview.h
     librecad/src/ui/main/init/lc_menufactory_main.cpp
     librecad/src/ui/main/init/lc_menufactory_main.h
     librecad/src/ui/main/init/lc_toolbarfactory.cpp
     librecad/src/ui/main/init/lc_toolbarfactory.h
     librecad/src/ui/main/init/lc_widgetfactory.cpp
     librecad/src/ui/main/init/lc_widgetfactory.h
     librecad/src/ui/main/lc_appwindowaware.cpp
     librecad/src/ui/main/lc_appwindowaware.h
     librecad/src/ui/main/lc_defaultactioncontext.cpp
     librecad/src/ui/main/lc_defaultactioncontext.h
     librecad/src/ui/main/lc_mdiapplicationwindow.cpp
     librecad/src/ui/main/lc_mdiapplicationwindow.h
     librecad/src/ui/main/mainwindowx.cpp
     librecad/src/ui/main/mainwindowx.h
     librecad/src/ui/main/persistence/lc_documentsstorage.cpp
     librecad/src/ui/main/persistence/lc_documentsstorage.h
     librecad/src/ui/main/qc_applicationwindow.cpp
     librecad/src/ui/main/qc_applicationwindow.h
    librecad/src/ui/main/lc_layouttabbar.cpp
    librecad/src/ui/main/lc_layouttabbar.h
     librecad/src/ui/main/qc_mdiwindow.cpp
     librecad/src/ui/main/qc_mdiwindow.h
     librecad/src/ui/main/release_check/lc_releasechecker.cpp
     librecad/src/ui/main/release_check/lc_releasechecker.h
     librecad/src/ui/main/support/lc_appwindowdialogsinvoker.cpp
     librecad/src/ui/main/support/lc_appwindowdialogsinvoker.h
     librecad/src/ui/main/support/lc_customstylehelper.cpp
     librecad/src/ui/main/support/lc_customstylehelper.h
     librecad/src/ui/main/support/lc_gridviewinvoker.cpp
     librecad/src/ui/main/support/lc_gridviewinvoker.h
     librecad/src/ui/main/support/lc_infocursorsettingsmanager.cpp
     librecad/src/ui/main/support/lc_infocursorsettingsmanager.h
     librecad/src/ui/main/support/lc_lastopenfilesopener.cpp
     librecad/src/ui/main/support/lc_lastopenfilesopener.h
     librecad/src/ui/main/support/qg_recentfiles.cpp
     librecad/src/ui/main/support/qg_recentfiles.h
     librecad/src/ui/main/workspaces/lc_workspacesinvoker.cpp
     librecad/src/ui/main/workspaces/lc_workspacesinvoker.h
     librecad/src/ui/main/workspaces/lc_workspacesmanager.cpp
     librecad/src/ui/main/workspaces/lc_workspacesmanager.h

     librecad/src/ui/qg_actionhandler.cpp
     librecad/src/ui/qg_actionhandler.h
     librecad/src/ui/view/lc_centralwidget.cpp
     librecad/src/ui/view/lc_centralwidget.h
     librecad/src/ui/view/lc_printpreviewview.cpp
     librecad/src/ui/view/lc_printpreviewview.h
     librecad/src/ui/view/qg_graphicview.cpp
     librecad/src/ui/view/qg_graphicview.h
     librecad/src/lib/actions/options/lc_tool_options_properties_container_provider.h
     librecad/src/lib/actions/options/lc_action_options_support.cpp
     librecad/src/lib/actions/options/lc_action_options_support.h
     librecad/src/lib/actions/options/lc_action_options_editor.h
     librecad/src/lib/actions/options/lc_action_options_editor_typed.h
     librecad/src/lib/actions/options/lc_action_options_editor_typed.cpp
     librecad/src/lib/actions/options/lc_action_options_properties_filler.cpp
     librecad/src/lib/actions/options/lc_action_options_properties_filler.h
     librecad/src/ui/action_options/line/lc_line_radiant_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_radiant_options_filler.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/lc_property_container_builder.h
     librecad/src/ui/dock_widgets/property_sheet/metaentity/lc_property_container_builder.cpp
     librecad/src/lib/actions/options/lc_action_options_base.cpp
     librecad/src/lib/actions/options/lc_action_options_base.h
     librecad/src/ui/action_options/line/lc_line_angle_rel_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_angle_rel_options_filler.h
     librecad/src/ui/action_options/line/lc_slice_divide_options_filler.cpp
     librecad/src/ui/action_options/line/lc_slice_divide_options_filler.h
     librecad/src/ui/action_options/misc/lc_center_mark_options_filler.cpp
     librecad/src/ui/action_options/misc/lc_center_mark_options_filler.h
     librecad/src/ui/action_options/misc/lc_center_line_options_filler.cpp
     librecad/src/ui/action_options/misc/lc_center_line_options_filler.h
     librecad/src/ui/action_options/misc/lc_draw_bounding_box_options_filler.cpp
     librecad/src/ui/action_options/misc/lc_draw_bounding_box_options_filler.h
     librecad/src/ui/action_options/line/lc_line_angle_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_angle_options_filler.h
     librecad/src/ui/action_options/line/lc_line_parallel_through_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_parallel_through_options_filler.h
     librecad/src/ui/action_options/line/lc_line_parallel_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_parallel_options_filler.h
     librecad/src/ui/action_options/line/lc_line_snake_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_snake_options_filler.h
     librecad/src/ui/action_options/line/lc_line_from_point_to_line_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_from_point_to_line_options_filler.h
     librecad/src/ui/action_options/line/lc_line_bisector_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_bisector_options_filler.h
     librecad/src/ui/action_options/line/lc_line_rel_angle_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_rel_angle_options_filler.h
     librecad/src/ui/action_options/circle/lc_circle_by_arc_options_filler.cpp
     librecad/src/ui/action_options/circle/lc_circle_by_arc_options_filler.h
     librecad/src/ui/action_options/line/lc_line_options_filler.cpp
     librecad/src/ui/action_options/line/lc_line_options_filler.h
     librecad/src/ui/action_options/line/lc_line_options_widget.cpp
     librecad/src/ui/action_options/line/lc_line_options_widget.h
     librecad/src/ui/action_options/circle/lc_circle_center_radius_options_filler.cpp
     librecad/src/ui/action_options/circle/lc_circle_center_radius_options_filler.h
     librecad/src/ui/action_options/circle/lc_circle_tangental_2_entities_radius_options_filler.cpp
     librecad/src/ui/action_options/circle/lc_circle_tangental_2_entities_radius_options_filler.h
     librecad/src/ui/action_options/curve/lc_arc_2_points_options_widget_filler.cpp
     librecad/src/ui/action_options/curve/lc_arc_2_points_options_widget_filler.h
     librecad/src/ui/action_options/curve/lc_arc_center_point_param_options_filler.cpp
     librecad/src/ui/action_options/curve/lc_arc_center_point_param_options_filler.h
     librecad/src/ui/action_options/curve/lc_arc_tangential_options_filler.cpp
     librecad/src/ui/action_options/curve/lc_arc_tangential_options_filler.h
     librecad/src/ui/action_options/curve/lc_ellipse_arc_options_filler.cpp
     librecad/src/ui/action_options/curve/lc_ellipse_arc_options_filler.h
     librecad/src/ui/action_options/edit/lc_paste_transform_options_filler.cpp
     librecad/src/ui/action_options/edit/lc_paste_transform_options_filler.h
     librecad/src/ui/action_options/ellipse/lc_ellipse_1_point_options_filler.cpp
     librecad/src/ui/action_options/ellipse/lc_ellipse_1_point_options_filler.h
     librecad/src/ui/action_options/image/lc_image_options_filler.cpp
     librecad/src/ui/action_options/image/lc_image_options_filler.h
     librecad/src/ui/action_options/info/lc_info_dist_point_to_entity_options_filler.cpp
     librecad/src/ui/action_options/info/lc_info_dist_point_to_entity_options_filler.h
     librecad/src/ui/action_options/polygon/lc_polygon_options_filler.cpp
     librecad/src/ui/action_options/polygon/lc_polygon_options_filler.h
     librecad/src/ui/action_options/polygon/lc_polygon_side_side_options_filler.cpp
     librecad/src/ui/action_options/polygon/lc_polygon_side_side_options_filler.h
     librecad/src/ui/action_options/point/lc_points_line_options_filler.cpp
     librecad/src/ui/action_options/point/lc_points_line_options_filler.h
     librecad/src/ui/action_options/point/lc_points_lattice_options_filler.cpp
     librecad/src/ui/action_options/point/lc_points_lattice_options_filler.h
     librecad/src/ui/action_options/edit/lc_paste_to_points_options_filler.cpp
     librecad/src/ui/action_options/edit/lc_paste_to_points_options_filler.h
     librecad/src/ui/action_options/insert/lc_block_insert_options_filler.cpp
     librecad/src/ui/action_options/insert/lc_block_insert_options_filler.h
     librecad/src/ui/action_options/insert/lc_block_library_insert_options_filler.cpp
     librecad/src/ui/action_options/insert/lc_block_library_insert_options_filler.h
     librecad/src/ui/action_options/rect/lc_rectangle_1_point_options_filler.cpp
     librecad/src/ui/action_options/rect/lc_rectangle_1_point_options_filler.h
     librecad/src/ui/action_options/rect/lc_rectangle_abstract_options_filler.cpp
     librecad/src/ui/action_options/rect/lc_rectangle_abstract_options_filler.h
     librecad/src/ui/action_options/rect/lc_rectangle_2points_options_filler.cpp
     librecad/src/ui/action_options/rect/lc_rectangle_2points_options_filler.h
     librecad/src/ui/action_options/rect/lc_rectangle_3_points_options_filler.cpp
     librecad/src/ui/action_options/rect/lc_rectangle_3_points_options_filler.h
     librecad/src/ui/action_options/spline/lc_spline_options_filler.cpp
     librecad/src/ui/action_options/spline/lc_spline_options_filler.h
     librecad/src/ui/action_options/spline/lc_spline_explode_options_filler.cpp
     librecad/src/ui/action_options/spline/lc_spline_explode_options_filler.h
     librecad/src/ui/action_options/spline/lc_spline_from_polyline_options_filler.cpp
     librecad/src/ui/action_options/spline/lc_spline_from_polyline_options_filler.h
     librecad/src/ui/action_options/modify/lc_duplicate_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_duplicate_options_filler.h
     librecad/src/ui/action_options/modify/lc_line_join_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_line_join_options_filler.h
     librecad/src/ui/action_options/modify/lc_mirror_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_mirror_options_filler.h
     librecad/src/ui/action_options/modify/lc_align_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_align_options_filler.h
     librecad/src/ui/action_options/modify/lc_align_single_options_widget.cpp
     librecad/src/ui/action_options/modify/lc_align_single_options_widget.h
     librecad/src/ui/action_options/modify/lc_align_single_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_align_single_options_filler.h
     librecad/src/ui/action_options/modify/lc_align_ref_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_align_ref_options_filler.h
     librecad/src/ui/action_options/modify/lc_line_gap_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_line_gap_options_filler.h
     librecad/src/ui/action_options/modify/lc_bevel_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_bevel_options_filler.h
     librecad/src/ui/action_options/modify/lc_round_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_round_options_filler.h
     librecad/src/ui/action_options/modify/lc_trim_amount_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_trim_amount_options_filler.h
     librecad/src/ui/action_options/modify/lc_offset_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_offset_options_filler.h
     librecad/src/ui/action_options/modify/lc_move_rotate_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_move_rotate_options_filler.h
     librecad/src/ui/action_options/modify/lc_move_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_move_options_filler.h
     librecad/src/ui/action_options/modify/lc_rotate_2_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_rotate_2_options_filler.h
     librecad/src/ui/action_options/modify/lc_stretch_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_stretch_options_filler.h
     librecad/src/ui/action_options/other/lc_ucs_create_options_filler.cpp
     librecad/src/ui/action_options/other/lc_ucs_create_options_filler.h
     librecad/src/ui/action_options/modify/lc_scale_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_scale_options_filler.h
     librecad/src/ui/action_options/modify/lc_rotate_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_rotate_options_filler.h
     librecad/src/ui/action_options/polyline/lc_polyline_equidistant_options_filler.cpp
     librecad/src/ui/action_options/polyline/lc_polyline_equidistant_options_filler.h
     librecad/src/ui/action_options/polyline/lc_polyline_options_filler.cpp
     librecad/src/ui/action_options/polyline/lc_polyline_options_filler.h
     librecad/src/ui/action_options/text/lc_text_options_filler.cpp
     librecad/src/ui/action_options/text/lc_text_options_filler.h
     librecad/src/ui/action_options/text/lc_m_text_options_filler.cpp
     librecad/src/ui/action_options/text/lc_m_text_options_filler.h
     librecad/src/ui/action_options/selection/lc_select_window_options_filler.cpp
     librecad/src/ui/action_options/selection/lc_select_window_options_filler.h
     librecad/src/ui/action_options/print_preview/lc_print_preview_options_filler.cpp
     librecad/src/ui/action_options/print_preview/lc_print_preview_options_filler.h
     librecad/src/lib/engine/document/lc_plot_settings.cpp
     librecad/src/lib/engine/document/lc_plot_settings.h
     librecad/src/lib/engine/overlays/references/lc_ref_snap_mark.cpp
     librecad/src/lib/engine/overlays/references/lc_ref_snap_mark.h
     librecad/src/lib/engine/overlays/references/lc_ref_snap_construction_line.cpp
     librecad/src/lib/engine/overlays/references/lc_ref_snap_construction_line.h
     librecad/src/lib/engine/overlays/references/lc_ref_snap_line.cpp
     librecad/src/lib/engine/overlays/references/lc_ref_snap_line.h
     librecad/src/lib/engine/overlays/references/lc_ref_snap_circle.cpp
     librecad/src/lib/engine/overlays/references/lc_ref_snap_circle.h
     librecad/src/lib/engine/overlays/references/lc_ref_snap_entity.cpp
     librecad/src/lib/engine/overlays/references/lc_ref_snap_entity.h
     librecad/src/lib/engine/overlays/references/lc_ref_snap_arc.cpp
     librecad/src/lib/engine/overlays/references/lc_ref_snap_arc.h
     librecad/src/lib/gui/lc_relative_point_input_widget.cpp
     librecad/src/lib/gui/lc_relative_point_input_widget.h
     librecad/src/lib/gui/lc_relative_point_data.h
     librecad/src/ui/components/relative_position_assistant/lc_relative_position_evaluator.cpp
     librecad/src/ui/components/relative_position_assistant/lc_relative_position_evaluator.h
     librecad/src/ui/action_options/polygon/lc_star_options_filler.cpp
     librecad/src/ui/action_options/polygon/lc_star_options_filler.h
     librecad/src/ui/action_options/modify/lc_break_divide_options_filler.cpp
     librecad/src/ui/action_options/modify/lc_break_divide_options_filler.h
     librecad/src/lib/actions/visual_snap/lc_visual_snap_manager.cpp
     librecad/src/lib/actions/visual_snap/lc_visual_snap_manager.h
     librecad/src/lib/actions/visual_snap/lc_visual_snap_solution_solver.cpp
     librecad/src/lib/actions/visual_snap/lc_visual_snap_solution_solver.h
     librecad/src/lib/actions/visual_snap/lc_visual_snap_solution_visualizer.cpp
     librecad/src/lib/actions/visual_snap/lc_visual_snap_solution_visualizer.h
     librecad/src/lib/actions/visual_snap/lc_visual_snap_solution.h
     librecad/src/lib/actions/visual_snap/lc_visual_snap_options.cpp
     librecad/src/lib/actions/visual_snap/lc_visual_snap_options.h
     librecad/src/lib/actions/visual_snap/lc_visual_snap_data.cpp
     librecad/src/lib/actions/visual_snap/lc_visual_snap_data.h
     librecad/src/ui/action_options/lc_action_options_properties_filler_base.cpp
     librecad/src/ui/action_options/lc_action_options_properties_filler_base.h
     librecad/src/lib/actions/options/lc_property_sheet_interface.h
)

# Compile the bundled parser once for the application archive and Plot Equation.
add_library(lc_muparser OBJECT
     libraries/muparser/include/muParser.h
     libraries/muparser/include/muParserBase.h
     libraries/muparser/include/muParserBytecode.h
     libraries/muparser/include/muParserCallback.h
     libraries/muparser/include/muParserDef.h
     libraries/muparser/include/muParserError.h
     libraries/muparser/include/muParserFixes.h
     libraries/muparser/include/muParserInt.h
     libraries/muparser/include/muParserTemplateMagic.h
     libraries/muparser/include/muParserToken.h
     libraries/muparser/include/muParserTokenReader.h
     libraries/muparser/src/muParser.cpp
     libraries/muparser/src/muParserBase.cpp
     libraries/muparser/src/muParserBytecode.cpp
     libraries/muparser/src/muParserCallback.cpp
     libraries/muparser/src/muParserError.cpp
     libraries/muparser/src/muParserInt.cpp
     libraries/muparser/src/muParserTokenReader.cpp
)

set_target_properties(lc_muparser PROPERTIES
    POSITION_INDEPENDENT_CODE ON AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_include_directories(lc_muparser PUBLIC libraries/muparser/include)
# Match Qt's Windows Unicode settings in the parser and its callers.
target_link_libraries(lc_muparser PRIVATE Qt6::Core)

# Static library from shared sources
add_subdirectory(libraries/qtbidi)
set_source_files_properties(
    librecad/src/lib/engine/document/entities/lc_textbidi.cpp
    librecad/src/lib/engine/document/entities/lc_textlayout.cpp
    librecad/src/lib/engine/document/entities/tests/lc_textlayout_tests.cpp
    librecad/src/lib/engine/document/entities/tests/lc_textbidi_tests.cpp PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/libraries/qtbidi")

if(APPLE)
    set(LIBRECAD_PLUGIN_INSTALL_DIR "bin/LibreCAD.app/Contents/PlugIns/LibreCAD"
        CACHE STRING "Plugin destination, relative to CMAKE_INSTALL_PREFIX or absolute")
else()
    set(LIBRECAD_PLUGIN_INSTALL_DIR "bin/resources/plugins"
        CACHE STRING "Plugin destination, relative to CMAKE_INSTALL_PREFIX or absolute")
endif()

# Let RS_System find plugins wherever they are installed.
if(IS_ABSOLUTE "${LIBRECAD_PLUGIN_INSTALL_DIR}")
    set(LC_PLUGIN_INSTALL_DIR "${LIBRECAD_PLUGIN_INSTALL_DIR}")
else()
    set(LC_PLUGIN_INSTALL_DIR "${CMAKE_INSTALL_PREFIX}/${LIBRECAD_PLUGIN_INSTALL_DIR}")
endif()
file(TO_CMAKE_PATH "${LC_PLUGIN_INSTALL_DIR}" LC_PLUGIN_INSTALL_DIR)

qt_add_library (librecad_lib STATIC
                ${SHARED_SOURCES}
)
# MUPARSER_STATIC, LC_VERSION and LC_PRERELEASE are already set for every
# target by the add_compile_definitions() calls near the top of this file.
# Repeating them here only gave them room to drift apart, and they did: this
# block pinned LC_VERSION a release behind the global one, so every object in
# the target was compiled with both -D's and a -Wmacro-redefined warning.
target_compile_definitions (librecad_lib PRIVATE
                            DWGSUPPORT
                            LC_PLUGIN_INSTALL_DIR="${LC_PLUGIN_INSTALL_DIR}"
)
target_include_directories(librecad_lib PRIVATE
    ${SHARED_INCLUDES}
)

target_link_libraries (librecad_lib PRIVATE
                       lc_muparser
                       lcqtbidi
                       LibreCAD::OpenType
                       Qt6::Core Qt6::Widgets Qt6::Gui Qt6::PrintSupport Qt6::Svg Qt6::Network
)
set_property (TARGET librecad_lib PROPERTY AUTOUIC_OPTIONS --connections string)

# Filter work otherwise pulls the complete application library into a compile
# check. Keep this object-only target opt-in so the normal implementation loop
# validates RS_FilterDXFRW without rebuilding unrelated GUI translation units.
add_library(librecad_filter_compile_check OBJECT EXCLUDE_FROM_ALL
    ${LIBRECAD_DXFRW_FILTER_SOURCES}
)
set_target_properties(librecad_filter_compile_check PROPERTIES
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
)
target_include_directories(librecad_filter_compile_check PRIVATE
    ${SHARED_INCLUDES}
)
target_link_libraries(librecad_filter_compile_check PRIVATE
    Qt6::Core Qt6::Widgets Qt6::Gui Qt6::PrintSupport Qt6::Svg Qt6::Network
)
target_compile_features(librecad_filter_compile_check PRIVATE cxx_std_17)
target_compile_definitions(librecad_filter_compile_check PRIVATE
    DWGSUPPORT
)

if (WIN32)
    target_link_libraries(librecad_lib PRIVATE dwmapi)
    target_compile_definitions (librecad_lib PRIVATE _USE_MATH_DEFINES)
    target_compile_definitions(librecad_filter_compile_check PRIVATE
        _USE_MATH_DEFINES)
endif ()

if (MSVC)
    target_compile_options(librecad_lib PRIVATE /bigobj)
    target_compile_options(librecad_filter_compile_check PRIVATE /bigobj)
endif ()

set (MAIN_SOURCES
     librecad/src/main/main.cpp
    librecad/src/main/console_command_utils.cpp
    librecad/src/main/console_command_utils.h
    librecad/src/main/console_dxf2dwg.cpp
    librecad/src/main/console_dxf2dwg.h
     librecad/src/main/console_dxf2pdf/console_dxf2pdf.cpp
     librecad/src/main/console_dxf2pdf/console_dxf2pdf.h
     librecad/src/main/console_dxf2pdf/pdf_print_loop.cpp
     librecad/src/main/console_dxf2pdf/pdf_print_loop.h
     librecad/src/main/console_dxf2png.cpp
     librecad/src/main/console_dxf2png.h
     librecad/src/ui/dialogs/main/qg_dlginitial.cpp
     librecad/src/ui/dialogs/main/qg_dlginitial.h
     ${LIBRECAD_RES}
)

# Main executable
qt_add_executable (librecad
                   ${MAIN_SOURCES}
)

# On macOS, produce a proper bundle: the capitalized name (LibreCAD.app with
# Contents/MacOS/LibreCAD) used by the qmake release build, a filled-in
# Info.plist and the app icon. The Linux binary stays lowercase "librecad".
if(APPLE)
    # Info.plist.app is shared with the qmake build and uses @TOKEN@
    # placeholders. Fill them here (configure_file @ONLY) so the bundle gets a
    # valid name, version and icon instead of empty values. The bundle
    # identifier is spelled out in the template itself.
    set(ICON "librecad.icns")
    set(EXECUTABLE "LibreCAD")
    set(FULL_VERSION "${PROJECT_VERSION}")
    set(TYPEINFO "????")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/Info.plist.app"
        "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
        @ONLY)
    unset(ICON)
    unset(EXECUTABLE)
    unset(FULL_VERSION)
    unset(TYPEINFO)

    # Copy the application icon into the bundle's Resources.
    set(LIBRECAD_ICNS "${CMAKE_CURRENT_SOURCE_DIR}/librecad/res/images/librecad.icns")
    set_source_files_properties("${LIBRECAD_ICNS}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources")
    target_sources(librecad PRIVATE "${LIBRECAD_ICNS}")

    set_target_properties(librecad PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
        OUTPUT_NAME LibreCAD
    )
endif()

# On Windows, LibreCAD is a GUI program, as in the 2.2.1 releases. A console
# program opens a console window behind the main window, and closing that window
# ends LibreCAD without asking to save. The converters (librecad dxf2pdf ...)
# attach to the console they are started from. LIBRECAD_WINDOWS_CONSOLE=ON keeps
# the console window, which shows the debug output.
if(WIN32)
    option(LIBRECAD_WINDOWS_CONSOLE "Build the Windows program with a console window for debug output" OFF)
    if(NOT LIBRECAD_WINDOWS_CONSOLE)
        set_target_properties(librecad PROPERTIES WIN32_EXECUTABLE ON)
    endif()
endif()

target_include_directories (librecad PRIVATE
                            ${SHARED_INCLUDES}
)
target_compile_definitions(librecad PRIVATE
    DWGSUPPORT
)
target_link_libraries (librecad PRIVATE
                       librecad_lib
                       Qt6::Core Qt6::Widgets Qt6::Gui Qt6::PrintSupport Qt6::Svg Qt6::Network
)

# A headless helper for one request, or one batch. Keep it beside the application so the parent
# never resolves a command from PATH or from drawing-controlled metadata.
add_executable(librecad_offset_worker
    librecad/src/lib/offset_worker/lc_offsetworkerkernel.cpp
    librecad/src/lib/offset_worker/lc_offsetworkermain.cpp
)
target_include_directories(librecad_offset_worker PRIVATE ${SHARED_INCLUDES})
target_compile_features(librecad_offset_worker PRIVATE cxx_std_17)
target_link_libraries(librecad_offset_worker PRIVATE librecad_lib
    Qt6::Core Qt6::Widgets Qt6::Gui Qt6::PrintSupport Qt6::Svg Qt6::Network)
target_compile_definitions(librecad_offset_worker PRIVATE DWGSUPPORT)
if(WIN32)
    target_compile_definitions(librecad_offset_worker PRIVATE _USE_MATH_DEFINES)
endif()
set_target_properties(librecad_offset_worker PROPERTIES
    OUTPUT_NAME LibreCADOffsetWorker
    RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:librecad>"
)
add_dependencies(librecad librecad_offset_worker)
if(APPLE)
    install(TARGETS librecad_offset_worker RUNTIME DESTINATION bin/LibreCAD.app/Contents/MacOS
        COMPONENT OffsetWorker)
else()
    install(TARGETS librecad_offset_worker RUNTIME DESTINATION bin COMPONENT OffsetWorker)
endif()

if(APPLE)
    install(TARGETS librecad
        RUNTIME DESTINATION bin
        BUNDLE DESTINATION bin
    )
else()
install (TARGETS librecad RUNTIME DESTINATION bin)
endif()

# Translations
set(TS_DIR librecad/ts)
set(TS_FILES
    librecad/ts/librecad_ar.ts
    librecad/ts/librecad_ca.ts
    librecad/ts/librecad_cs.ts
    librecad/ts/librecad_da.ts
    librecad/ts/librecad_de.ts
    librecad/ts/librecad_el.ts
    librecad/ts/librecad_en_au.ts
    librecad/ts/librecad_en.ts
    librecad/ts/librecad_es_ar.ts
    librecad/ts/librecad_es_bo.ts
    librecad/ts/librecad_es_cl.ts
    librecad/ts/librecad_es_co.ts
    librecad/ts/librecad_es_cr.ts
    librecad/ts/librecad_es_do.ts
    librecad/ts/librecad_es_ec.ts
    librecad/ts/librecad_es_gt.ts
    librecad/ts/librecad_es_hn.ts
    librecad/ts/librecad_es_mx.ts
    librecad/ts/librecad_es_ni.ts
    librecad/ts/librecad_es_pa.ts
    librecad/ts/librecad_es_pe.ts
    librecad/ts/librecad_es_pr.ts
    librecad/ts/librecad_es_py.ts
    librecad/ts/librecad_es_sv.ts
    librecad/ts/librecad_es.ts
    librecad/ts/librecad_es_us.ts
    librecad/ts/librecad_es_uy.ts
    librecad/ts/librecad_es_ve.ts
    librecad/ts/librecad_et.ts
    librecad/ts/librecad_eu.ts
    librecad/ts/librecad_fi.ts
    librecad/ts/librecad_fr.ts
    librecad/ts/librecad_gl.ts
    librecad/ts/librecad_he.ts
    librecad/ts/librecad_hi.ts
    librecad/ts/librecad_hu.ts
    librecad/ts/librecad_id_id.ts
    librecad/ts/librecad_it.ts
    librecad/ts/librecad_ja.ts
    librecad/ts/librecad_ka.ts
    librecad/ts/librecad_ko.ts
    librecad/ts/librecad_lo.ts
    librecad/ts/librecad_lv.ts
    librecad/ts/librecad_mk.ts
    librecad/ts/librecad_nl.ts
    librecad/ts/librecad_no.ts
    librecad/ts/librecad_pa.ts
    librecad/ts/librecad_pl.ts
    librecad/ts/librecad_pt_br.ts
    librecad/ts/librecad_pt_pt.ts
    librecad/ts/librecad_ro_ro.ts
    librecad/ts/librecad_ru.ts
    librecad/ts/librecad_sk.ts
    librecad/ts/librecad_sl.ts
    librecad/ts/librecad_sq_al.ts
    librecad/ts/librecad_sr.ts
    librecad/ts/librecad_sr_ba.ts
    librecad/ts/librecad_sr_me.ts
    librecad/ts/librecad_sr_rs.ts
    librecad/ts/librecad_sv.ts
    librecad/ts/librecad_ta.ts
    librecad/ts/librecad_th.ts
    librecad/ts/librecad_tr.ts
    librecad/ts/librecad_uk.ts
    librecad/ts/librecad_zh_cn.ts
    librecad/ts/librecad_zh_tw.ts
)

if(APPLE)
    set(LIBRECAD_DATA_INSTALL_DIR "bin/LibreCAD.app/Contents/Resources")
elseif(WIN32)
    set(LIBRECAD_DATA_INSTALL_DIR "bin/resources")
else()
    set(LIBRECAD_DATA_INSTALL_DIR "share/librecad")
endif()

set(LIBRECAD_TRANSLATION_OPTIONS)
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.7)
    list(APPEND LIBRECAD_TRANSLATION_OPTIONS IMMEDIATE_CALL)
endif()
qt_add_translations(librecad ${LIBRECAD_TRANSLATION_OPTIONS}
    TS_FILE_DIR ${TS_DIR} TS_FILES ${TS_FILES}
    QM_FILES_OUTPUT_VARIABLE QM_FILES)
# Keep the fallback catalogs and their build dependencies when also installing files.
qt_add_resources(librecad "librecad_translations"
    PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${QM_FILES})
install(FILES ${QM_FILES}
    DESTINATION "${LIBRECAD_DATA_INSTALL_DIR}/qm" COMPONENT Resources
)

foreach(resource_dir fonts patterns library stylesheets styling)
    install(DIRECTORY "librecad/support/${resource_dir}/"
        DESTINATION "${LIBRECAD_DATA_INSTALL_DIR}/${resource_dir}" COMPONENT Resources)
endforeach()

if(UNIX AND NOT APPLE)
    install(FILES "desktop/librecad.1"
        DESTINATION "share/man/man1" COMPONENT Resources)
    install(FILES "desktop/librecad.desktop"
        DESTINATION "share/applications" COMPONENT Resources)
    install(FILES "librecad/res/images/librecad.png"
        DESTINATION "share/pixmaps" COMPONENT Resources)
    install(FILES "desktop/librecad.sharedmimeinfo"
        DESTINATION "share/mime/packages" RENAME "librecad.xml" COMPONENT Resources)
    install(FILES "desktop/org.librecad.librecad.appdata.xml"
        DESTINATION "share/metainfo" COMPONENT Resources)
endif()

# Optional ttf2lff
if (FREETYPE_FOUND AND NOT WIN32)
    add_executable (ttf2lff
                    tools/ttf2lff/main.cpp)
    target_link_libraries (ttf2lff PRIVATE ${FREETYPE_LIBRARIES})
    target_include_directories (ttf2lff PRIVATE
                                ${FREETYPE_INCLUDE_DIRS}
                                ${SHARED_INCLUDES}
    )
    install (TARGETS ttf2lff RUNTIME DESTINATION bin)
endif ()

add_subdirectory (libraries/lciconengine)
add_subdirectory (plugins)

# File Explorer thumbnails for .dxf and .dwg: a COM DLL built on libdxfrw and
# GDI+, without Qt. See tools/thumbnailer/README.md.
if (WIN32 AND MSVC)
    option (BUILD_THUMBNAILER "Build the File Explorer thumbnail handler for DXF and DWG" ON)
    if (BUILD_THUMBNAILER)
        add_subdirectory (tools/thumbnailer)
    endif ()
endif ()

add_custom_target(librecad_plugin_translations)
qt_add_lrelease(librecad_plugin_translations TS_FILES ${PLUGIN_TS_FILES}
    QM_FILES_OUTPUT_VARIABLE PLUGIN_QM_FILES)
qt_add_resources(librecad "librecad_plugin_translations"
    PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${PLUGIN_QM_FILES})
install(FILES ${PLUGIN_QM_FILES}
    DESTINATION "${LIBRECAD_DATA_INSTALL_DIR}/qm" COMPONENT Resources)

option (BUILD_TESTS "Build unit tests for LibreCAD" OFF)
option (LIBRECAD_REGISTER_FULL_TESTS
        "Register the complete LibreCAD test executable with CTest" OFF)
option (LIBRECAD_REGISTER_INTEGRATION_TESTS
        "Register LibreCAD-linked DWG/DXF fast lanes with CTest" OFF)
option (LIBRECAD_REGISTER_FORMAT_TESTS
        "Register separate DWG and DXF parser lanes with CTest" OFF)
option (LIBRECAD_REGISTER_CROSS_READ_SMOKE
        "Register the cross-reader DWG fixture smoke test with CTest" OFF)
option (LIBRECAD_REGISTER_TEXT_FOUNDATION_TESTS
        "Register headless text/source-state foundation tests with CTest" OFF)
option (LIBRECAD_REGISTER_OFFSET_WORKER_TESTS
        "Register the separately built native offset worker tests with CTest" OFF)

if (BUILD_TESTS)
    enable_testing()

    # Keep ordinary CTest feedback bounded to deterministic unit checks. The
    # same exclusions are used by the shell harness and cover every known
    # process-heavy or developer-local tag.
    set(LIBRECAD_FAST_TEST_EXCLUDES
        "~[.]" "~[.slow]" "~[slow]" "~[corpus]" "~[external]"
        "~[external-reader]" "~[fixture]")

    # Catch2 v3 is provided as an installed package (e.g. via vcpkg or a source
    # install); point CMAKE_PREFIX_PATH at it. Falls back to the externals/Catch2
    # submodule if that is present instead.
    find_package(Catch2 3 QUIET)
    if(NOT Catch2_FOUND)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/externals/Catch2/CMakeLists.txt")
            message(STATUS "Catch2 v3 package not found; using externals/Catch2 submodule")
            add_subdirectory(externals/Catch2 EXCLUDE_FROM_ALL)
        else()
            message(FATAL_ERROR
                "BUILD_TESTS=ON requires Catch2 v3, but no installed package was found "
                "and the externals/Catch2 submodule is not checked out. Either install "
                "Catch2 v3 (and set CMAKE_PREFIX_PATH if needed) or run: "
                "git submodule update --init externals/Catch2")
        endif()
    endif()

    # The wire codec needs neither document state nor a GUI application.
    add_executable(librecad_offset_worker_wire_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_offsetworkerwire.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetworkerwire_tests.cpp)
    set_target_properties(librecad_offset_worker_wire_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(librecad_offset_worker_wire_tests PRIVATE
        librecad/src/lib/engine/document/entities)
    target_compile_features(librecad_offset_worker_wire_tests PRIVATE cxx_std_17)
    target_link_libraries(librecad_offset_worker_wire_tests PRIVATE
        Qt6::Core Catch2::Catch2WithMain)
    if (LIBRECAD_REGISTER_OFFSET_WORKER_TESTS)
        add_test(NAME offset_worker_wire COMMAND librecad_offset_worker_wire_tests
            "[lc-offsetcurve][worker-protocol][wire]")
    endif ()

    # A Catch2 listener that gives each test process a settings store of its own
    # (see librecad/src/test/lc_testsettingsisolation.h). It registers itself
    # through a static object, so every test executable that links the
    # application library needs the object linked directly.
    set(LIBRECAD_TEST_SETTINGS_ISOLATION_SOURCE
        librecad/src/test/lc_testsettingsisolation.cpp)

    # Gives each test process a temporary directory of its own (see
    # librecad/src/test/lc_testtempdirectory.h). It works through a static
    # object too and needs neither Qt nor the application library, so the
    # parser-only executables list it among their sources as well. Its test
    # starts a second process through Qt; besides the complete executable, the
    # two lanes that CI runs on Linux and Windows list it.
    set(LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE
        librecad/src/test/lc_testtempdirectory.cpp)
    set(LIBRECAD_TEST_TEMP_DIRECTORY_TEST_SOURCE
        librecad/src/test/lc_testtempdirectorytests.cpp)

    set(LIBRECAD_OFFSET_IMPORT_TEST_SOURCES
        librecad/src/lib/filters/tests/lc_offsetcurve_stagedimport_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_typedsource_import_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_typedsource_promotion_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_polylineimport_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_splineimport_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_knotimport_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_branchimport_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_translatedparabolaimport_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_translatedpolylineimport_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_conictranslation_import_tests.cpp)

    # The complete test executable is a milestone/release target. Keep it out
    # of the default build so ordinary incremental application and library
    # builds do not compile every unrelated test translation unit.
    qt_add_executable(librecad_tests
	EXCLUDE_FROM_ALL
	${LIBRECAD_TEST_SETTINGS_ISOLATION_SOURCE}
	${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE}
	# this is needed to allow testing methods used by main()
	# main() is excluded when BUILD_TEST=ON
	${MAIN_SOURCES}
        ${LIBRECAD_RES}
	### The actual tests
        librecad/src/lib/engine/document/fonts/tests/unicode_font_tests.cpp
        librecad/src/lib/engine/document/fonts/tests/rs_font_tests.cpp
        librecad/src/lib/engine/document/fonts/tests/lc_font_lff_coordinates_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_splinehelper_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_hyperbola_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_parabola_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_ellipse_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_ellipse_length_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_ellipse_nearest_dist_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_ellipse_axis_swap_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_spline_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_spline_intersection_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_spline_fitpoints_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_spline_move_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_splinepoints_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_splinepoints_fit_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_spline_d0_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_curveoffset_materialized_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_curveoffset_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_curveoffset_source_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_curveoffset_family_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_parametriccurveintersection_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_certifiedcurveintersection_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_certifiedcurveintersection_budget_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_curveoffset_trim_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_curveoffset_region_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_curveoffsetellipsetests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_geometry_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_geometry_critical_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_geometry_reference_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_geometry_events_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_geometry_cache_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_geometry_topology_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_edit_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcreationpublication_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_grips_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_grip_order_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurvetransform_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurveagain_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_types_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_cached_dispatch_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetsample_budget_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcachecontacts_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcontactmatching_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_topology_budget_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetpathsearch_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_curveoffset_backend_experiments.cpp
        librecad/src/lib/engine/document/entities/tests/lc_offsetoutputbudget_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_curveoffset_entity_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_circletests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_arctests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_dimarc_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_dimension_clipboard_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_polylineclosing_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_dimarrowtests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_hatch_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_secondmoment_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_hatchmovetests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_hatchdensity_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_hatchpattern_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_image_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_splinelayertests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_insert_transform_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_entitycontainer_replace_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_entitytype_coverage_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textbidi_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_mtext_bidi_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_text_bidi_tests.cpp
        librecad/src/lib/engine/document/entities/tests/text_bidi_regression_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_text_alignment_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_mtext_format_codes_tests.cpp
        librecad/src/lib/engine/document/container/tests/lc_container_ownership_tests.cpp
        librecad/src/lib/engine/document/container/tests/lc_copy_semantics_tests.cpp
        librecad/src/lib/engine/document/container/tests/lc_loopclassifier_tests.cpp
        librecad/src/lib/engine/document/container/tests/lc_looputils_tests.cpp
        librecad/src/lib/information/tests/lc_insidecontour_tests.cpp
        librecad/src/lib/engine/tests/rs_color_tests.cpp
        librecad/src/lib/engine/document/layers/tests/lc_layerlist_tests.cpp
        librecad/src/lib/engine/document/layers/tests/lc_layernames_tests.cpp
        librecad/src/lib/engine/document/layers/tests/lc_activelayer_tests.cpp
        librecad/src/lib/engine/document/layers/tests/lc_lockedhiddenlayer_tests.cpp
        librecad/src/lib/engine/document/tests/lc_trackedlistener_tests.cpp
        librecad/src/lib/engine/document/blocks/tests/lc_blocklist_tests.cpp
        librecad/src/lib/engine/document/ucs/tests/lc_ucslist_tests.cpp
        librecad/src/lib/engine/document/ucs/tests/lc_wcs_tests.cpp
        librecad/src/lib/engine/document/linetypes/tests/lc_linfile_tests.cpp
        librecad/src/lib/engine/document/linetypes/tests/lc_linetypelist_tests.cpp
        librecad/src/lib/engine/document/views/tests/lc_view_tests.cpp
        librecad/src/lib/engine/tests/rs_pen_tests.cpp
        librecad/src/lib/engine/tests/rs_units_tests.cpp
        librecad/src/lib/actions/tests/lc_snappercatchtests.cpp
        librecad/src/actions/drawing/tests/lc_offsetcurve_drag_tests.cpp
        librecad/src/lib/actions/tests/lc_modifiersinfo_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_action_modify_round_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_action_modify_trim_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_action_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_action_retention_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_parabola_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_typedsource_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_worker_tests.cpp
        librecad/src/lib/modification/tests/lc_curvesplit_tests.cpp
        librecad/src/lib/modification/tests/lc_trimbatch_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_action_modify_trim_batch_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_actionmodifylinejointests.cpp
        librecad/src/actions/drawing/modify/tests/lc_action_modify_move_tests.cpp
        librecad/src/actions/drawing/draw/hatch/tests/lc_actiondrawhatch_tests.cpp
        librecad/src/actions/drawing/draw/curve/tests/lc_actiondrawdualtests.cpp
        librecad/src/actions/drawing/draw/curve/tests/lc_actiondrawparabola4pointstests.cpp
        librecad/src/actions/drawing/draw/curve/tests/lc_actiondrawparabolafdtests.cpp
        librecad/src/actions/drawing/modify/tests/lc_action_modify_offset_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_action_modify_offset_view_tests.cpp
        librecad/src/actions/dock_widgets/library/tests/lc_action_block_library_insert_import_tests.cpp
        librecad/src/ui/dock_widgets/library_widget/tests/qg_librarywidget_thumbnail_tests.cpp
        librecad/src/ui/dock_widgets/library_widget/tests/qg_librarywidget_layout_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcurve_enable_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_action_offsetcurve_source_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_action_offsetcurve_restoreoriginal_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetmatrixtests.cpp
        librecad/src/lib/filters/tests/dwg_pre_r13_codepage_tests.cpp
        librecad/src/lib/filters/tests/dwg_pre_r13_section_size_tests.cpp
        librecad/src/lib/filters/tests/dwg_pre_r13_record_layout_tests.cpp
        librecad/src/lib/filters/tests/dwg_textcodec_tables_tests.cpp
        librecad/src/lib/filters/tests/lc_dwg_layer_flags_tests.cpp
        librecad/src/lib/filters/tests/dxf_cjk_codepage_tests.cpp
        librecad/src/lib/math/tests/lc_archparser_tests.cpp
        librecad/src/lib/math/tests/rs_math_tests.cpp
        librecad/src/lib/math/tests/lc_quadratic_tests.cpp
        librecad/src/lib/math/tests/lc_interval_tests.cpp
        librecad/src/lib/creation/tests/rs_creation_null_entity_tests.cpp
        librecad/src/lib/creation/tests/lc_creation_ellipse_tests.cpp
        librecad/src/lib/creation/tests/lc_offsetcurve_action_dispatch_tests.cpp
        librecad/src/actions/print_preview/tests/rs_actionprintpreview_tests.cpp
        librecad/src/lib/printing/tests/lc_printingtests.cpp
        librecad/src/lib/modification/tests/lc_copy_identity_tests.cpp
        librecad/src/lib/modification/tests/lc_copy_insert_transform_tests.cpp
        librecad/src/lib/modification/tests/lc_copy_insert_staging_tests.cpp
        librecad/src/lib/modification/tests/lc_copy_insert_preflight_tests.cpp
        librecad/src/actions/drawing/edit/tests/lc_action_paste_refusal_tests.cpp
        librecad/src/lib/modification/tests/lc_division_tests.cpp
        librecad/src/lib/modification/tests/lc_offsetcachetrim_tests.cpp
        librecad/src/lib/modification/tests/lc_offsetcachetrim_component_tests.cpp
        librecad/src/lib/modification/tests/rs_modification_trim_tests.cpp
        librecad/src/lib/modification/tests/rs_modification_spline_trim_tests.cpp
        librecad/src/lib/modification/tests/rs_modification_offset_tests.cpp
        librecad/src/lib/modification/tests/rs_modification_offsetcurve_tests.cpp
        librecad/src/lib/modification/tests/rs_modification_offsetcurveagain_tests.cpp
        librecad/src/lib/modification/tests/lc_offsetresultchecktests.cpp
        librecad/src/lib/modification/tests/rs_modification_attributes_tests.cpp
        librecad/src/lib/filters/tests/dwg_buffer_round_trip_tests.cpp
        librecad/src/lib/filters/tests/lc_layer_off_state_tests.cpp
        librecad/src/lib/filters/tests/spline_offset_representation_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcachetrim_file_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_exportdispatch_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_adapter_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_persistence_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_source_actions_persistence_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_source_trim_persistence_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_hostilefile_tests.cpp
        ${LIBRECAD_OFFSET_IMPORT_TEST_SOURCES}
        librecad/src/lib/filters/tests/lc_offsetcurve_matrix_tests.cpp
        librecad/src/lib/filters/tests/lc_offsetcurve_eed_packet_tests.cpp
        librecad/src/lib/filters/tests/dxf_xdata_codec_tests.cpp
        tests/lc_offsetcurvecarrier_tests.cpp
        tests/lc_offsetcurvexdata_tests.cpp
        librecad/src/lib/creation/tests/lc_action_draw_line_parallel_tests.cpp
        librecad/src/lib/creation/tests/lc_action_draw_fast_tests.cpp
        librecad/src/lib/creation/tests/lc_action_draw_circle_center_point_tests.cpp
        librecad/src/lib/creation/tests/lc_action_draw_circle_2points_radius_tests.cpp
        librecad/src/lib/creation/tests/lc_action_draw_polyline_tests.cpp
        librecad/src/lib/creation/tests/lc_action_draw_spline_tests.cpp
        librecad/src/lib/creation/tests/lc_action_draw_line_snake_commands_tests.cpp
        librecad/src/lib/creation/tests/lc_closedshapetoolstests.cpp
        librecad/src/cmd/tests/rs_commands_tests.cpp
        librecad/src/lib/engine/undo/tests/rs_undo_tests.cpp
        librecad/src/lib/filters/tests/dwg_entity_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/lc_attrib_embedded_mtext_dwg_tests.cpp
        librecad/src/lib/filters/tests/dwg_header_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_handseed_tests.cpp
        librecad/src/lib/filters/tests/lc_dwg_current_layer_tests.cpp
        librecad/src/lib/filters/tests/dwg_header_app_vars_tests.cpp
        librecad/src/lib/filters/tests/dwg_visibility_read_tests.cpp
        librecad/src/lib/filters/tests/libdxfrw_debug_tests.cpp
        librecad/src/lib/filters/tests/libdxfrw_qt_free_tests.cpp
        librecad/src/lib/filters/tests/dwg_object_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_class_table_tests.cpp
        librecad/src/lib/filters/tests/dwg_smoke_tests.cpp
        librecad/src/lib/filters/tests/lc_hatchloopcorpus_tests.cpp
        librecad/src/lib/filters/tests/dwg_write_smoke_tests.cpp
        librecad/src/lib/filters/tests/eed_tests.cpp
        librecad/src/lib/filters/tests/dbcolor_tests.cpp
        librecad/src/lib/filters/tests/family_exposure_tests.cpp
        librecad/src/lib/filters/tests/entity_metadata_tests.cpp
        librecad/src/lib/filters/tests/acsh_tests.cpp
        librecad/src/lib/filters/tests/acsh_shapes_tests.cpp
        librecad/src/lib/filters/tests/assoc_tests.cpp
        librecad/src/lib/filters/tests/objectcontext_leader_tests.cpp
        librecad/src/lib/filters/tests/datatable_tests.cpp
        librecad/src/lib/filters/tests/dynblock_tests.cpp
        librecad/src/lib/filters/tests/evalgraph_tests.cpp
        librecad/src/lib/filters/tests/dwg_handle_stream_tests.cpp
        librecad/src/lib/filters/tests/section_object_tests.cpp
        librecad/src/lib/filters/tests/dwg_gui_import_repro_tests.cpp
        # TODO(pre-existing master rot; not caused by SHP plan): references
        # removed RS_Graphic::setMargins()/getMarginLeft()/etc. — needs a port
        # to the current LC_PlotSettings-based API.  Excluded so librecad_tests
        # builds and Phase-0 shapelib coverage can run.
        # librecad/src/lib/filters/tests/rs_graphic_layouts_tests.cpp
        librecad/src/lib/filters/tests/mline_tests.cpp
        librecad/src/lib/filters/tests/underlay_tests.cpp
        librecad/src/lib/filters/tests/dxf_string_codec_tests.cpp
        librecad/src/lib/filters/tests/dxf_attribute_tests.cpp
        librecad/src/lib/filters/tests/insert_zscale_tests.cpp
        librecad/src/lib/filters/tests/block_insert_wipeout_tests.cpp
        librecad/src/lib/filters/tests/dxf_object_tests.cpp
        librecad/src/lib/filters/tests/mpolygon_tests.cpp
        librecad/src/lib/filters/tests/mpolygon_dwg_tests.cpp
        librecad/src/lib/filters/tests/lc_mpolygon_dxf_tests.cpp
        librecad/src/lib/filters/tests/lc_mpolygon_dwg_tests.cpp
        librecad/src/lib/filters/tests/mesh_tests.cpp
        librecad/src/lib/filters/tests/acis_wireframe_tests.cpp
        librecad/src/lib/filters/tests/helix_tests.cpp
        librecad/src/lib/filters/tests/acad_table_tests.cpp
        librecad/src/lib/filters/tests/field_dxf_tests.cpp
        librecad/src/lib/filters/tests/rtext_arctext_tests.cpp
        librecad/src/lib/filters/tests/large_radial_dim_dxf_tests.cpp
        librecad/src/lib/filters/tests/large_radial_dim_dwg_tests.cpp
        librecad/src/lib/filters/tests/visualstyle_dwg_tests.cpp
        librecad/src/lib/filters/tests/mleader_text_tests.cpp
        librecad/src/lib/filters/tests/mleader_dxf_context_tests.cpp
        librecad/src/lib/filters/tests/dxf_roundtrip_tests.cpp
        librecad/src/lib/filters/tests/dxf_line_width_mapping_tests.cpp
        librecad/src/lib/filters/tests/dxf_layer0_declared_tests.cpp
        librecad/src/lib/filters/tests/dxf_unknown_version_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_r2007_codepage_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_pre2007_codepage_tests.cpp
        librecad/src/lib/filters/tests/dxf_legacy_name_reference_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_reopen_dwg_export_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_shape_name_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_appid_registration_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_xdata_appid_tests.cpp
        librecad/src/lib/filters/tests/lc_hatch_angle_units_tests.cpp
        librecad/src/lib/filters/tests/lc_hatch_export_tests.cpp
        librecad/src/lib/filters/tests/lc_export_commit_tests.cpp
        librecad/src/lib/filters/tests/lc_attribute_export_tests.cpp
        librecad/src/lib/filters/tests/lc_offset_fit_source_characterization_tests.cpp
        librecad/src/lib/filters/tests/dxf_closed_spline_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_spline_points_dwg_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_fit_spline_tests.cpp
        librecad/src/lib/filters/tests/lc_hatch_closed_spline_export_tests.cpp
        librecad/src/lib/filters/tests/lc_hatch_periodic_quadratic_tests.cpp
        librecad/src/lib/filters/tests/jww_import_tests.cpp
        librecad/src/lib/filters/tests/byte_identity_harness.cpp
        librecad/src/lib/filters/tests/dxf_corpus_tests.cpp
        librecad/src/lib/filters/tests/i18n_codec_tests.cpp
        librecad/src/lib/filters/tests/i18n_caret_nfc_tests.cpp
        librecad/src/lib/filters/tests/dwg_decompress18_tests.cpp
        librecad/src/lib/filters/tests/dwg_object_frame_tests.cpp
        librecad/src/lib/filters/tests/dwg_safety_tests.cpp
        librecad/src/lib/filters/tests/dwg_tarch_tests.cpp
        librecad/src/lib/filters/tests/datastorage_tests.cpp
        librecad/src/lib/engine/settings/tests/rs_settings_migration_tests.cpp
        librecad/src/lib/engine/settings/tests/lc_settings_init_tests.cpp
        librecad/src/lib/engine/settings/tests/lc_settings_isolation_tests.cpp
        ${LIBRECAD_TEST_TEMP_DIRECTORY_TEST_SOURCE}
        librecad/src/lib/engine/document/tests/lc_graphic_unit_tests.cpp
        librecad/src/lib/gui/tests/rs_graphicview_close_tests.cpp
        librecad/src/lib/gui/tests/lc_coordinates_parser_tests.cpp
        librecad/src/lib/gui/tests/lc_grid_tests.cpp
        librecad/src/lib/gui/tests/rs_painter_tests.cpp
        librecad/src/actions/drawing/draw/dimensions/tests/rs_actiondimleader_tests.cpp
        librecad/src/ui/dock_widgets/command_line/tests/qg_commandwidget_tests.cpp
        librecad/src/ui/dock_widgets/layer_widget/tests/lc_layerblockwidgets_tests.cpp
        librecad/src/ui/dock_widgets/layer_widget/tests/lc_activelayerdocks_tests.cpp
        librecad/src/ui/dock_widgets/pen_palette/tests/lc_penpalette_apply_tests.cpp
        librecad/src/ui/dock_widgets/ucs_list/tests/lc_ucsviewsselectiondocks_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_propertysheetlifetime_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_offsetcurve_properties_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_offsetcurve_properties_async_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_offsetcurve_uihelpers_tests.cpp
        librecad/src/ui/components/utils/tests/lc_offsetcurve_names_tests.cpp
        librecad/src/ui/components/utils/tests/lc_offsetcurve_source_ui_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_layerstateproperties_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_propertysheet_polyline_closed_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_property_copy_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_property_linetype_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_propertysheetarctests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_propertysheetinserttests.cpp
        librecad/src/actions/dock_widgets/block/tests/lc_actionblockssave_tests.cpp
        librecad/src/ui/dock_widgets/ucs_list/tests/lc_ucslistmodel_tests.cpp
        librecad/src/ui/dock_widgets/views_list/tests/lc_namedviewsmodel_tests.cpp
        librecad/src/lib/generators/layers/tests/lc_layersexporter_tests.cpp
        librecad/src/lib/generators/makercamsvg/tests/lc_makercamsvg_tests.cpp
        librecad/src/ui/main/persistence/tests/lc_documentsstorage_tests.cpp
        librecad/src/ui/main/persistence/tests/lc_dwg_save_filter_tests.cpp
        librecad/src/ui/main/tests/lc_mdiwindow_close_tests.cpp
        librecad/src/ui/main/tests/lc_docklayout_tests.cpp
        librecad/src/ui/components/pen/tests/qg_widgetpen_tests.cpp
        librecad/src/ui/components/comboboxes/tests/qg_linetypebox_tests.cpp
        librecad/src/ui/components/comboboxes/tests/lc_colorbox_tests.cpp
        librecad/src/ui/components/toolbars/tests/qg_pentoolbar_tests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_entity_dialog_linetype_tests.cpp
        librecad/src/ui/dialogs/tests/lc_layer_dialog_linetype_tests.cpp
        librecad/src/ui/dialogs/actions/quick_selection/tests/lc_quickselection_linetype_tests.cpp
        librecad/src/ui/dock_widgets/pen_palette/tests/lc_penpalette_linetype_tests.cpp
        librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/tests/lc_dlgdimstylemanager_linetype_tests.cpp
        librecad/src/ui/dialogs/tests/lc_dialog_tests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_offsetcurve_propertiesdialog_tests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_offsetcurve_sourcepicker_tests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_offsetcurve_sourcereplacement_tests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_offsetcurve_sourcewatch_tests.cpp
        librecad/src/ui/dialogs/tests/lc_filedialog_tests.cpp
        librecad/src/ui/dialogs/tests/lc_language_selection_tests.cpp
        librecad/src/ui/dialogs/tests/lc_translation_catalog_tests.cpp
        librecad/src/ui/dialogs/tests/lc_infocursor_colors_tests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_propertieseditingwidgetinserttests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_propertieseditingwidgetlinetests.cpp
        librecad/src/ui/dock_widgets/block_widget/tests/lc_blockwidget_filter_tests.cpp
        librecad/src/ui/dialogs/settings/options_drawing/tests/lc_dlgoptionsdrawingtests.cpp
        librecad/src/ui/dialogs/settings/options_drawing/tests/lc_dlgloadlinetypes_tests.cpp
        librecad/src/ui/dialogs/settings/options_drawing/tests/lc_dlglinetypeeditor_tests.cpp
        librecad/src/ui/dialogs/settings/options_drawing/tests/lc_dlgexportlinetypes_tests.cpp
        librecad/src/ui/dialogs/settings/options_drawing/tests/lc_linetypestab_tests.cpp
        librecad/src/ui/dialogs/settings/options_widget/tests/lc_stylesheetoptiontests.cpp
        librecad/src/ui/dock_widgets/layers_tree/tests/lc_layertreewidget_tests.cpp
        librecad/src/ui/dock_widgets/layers_tree/tests/lc_layertreemodel_tests.cpp
        librecad/src/plugins/tests/qc_actiongetselect_tests.cpp
        librecad/src/plugins/tests/doc_plugin_offsetcurve_tests.cpp
        librecad/src/lib/gui/tests/lc_graphicviewrenderer_tests.cpp
        librecad/src/lib/gui/tests/lc_linetype_render_tests.cpp
        librecad/src/lib/gui/tests/lc_selected_insert_tests.cpp
        librecad/src/lib/gui/tests/lc_scrollmodel_tests.cpp
        librecad/src/lib/gui/tests/lc_graphicviewport_zoomauto_tests.cpp
        librecad/src/ui/view/tests/qg_graphicview_scroll_tests.cpp
        librecad/src/ui/view/tests/qg_graphicview_draft_lines_tests.cpp
        librecad/src/ui/view/tests/qg_scrollbar_band_tests.cpp
        librecad/src/ui/view/tests/lc_scroll_beyond_tests.cpp
        librecad/src/main/tests/console_command_utils_tests.cpp
        librecad/src/main/tests/lc_pdfprintlooptests.cpp
        librecad/src/main/tests/lc_consoleimporttests.cpp
        librecad/src/main/tests/lc_consolesvgexporttests.cpp
        # Shapelib safety-net tests.  shapelib sources are compiled into
        # librecad_lib (SHARED_SOURCES) since Phase 1b, so the test target
        # only needs the test file itself.
        librecad/src/lib/filters/tests/shp_shapelib_tests.cpp
        librecad/src/lib/filters/tests/shp_import_filter_tests.cpp
    )
    add_custom_target(librecad_test_translations DEPENDS ${QM_FILES})
    add_dependencies(librecad_tests librecad_test_translations)

    # Include directories for rs_math.h and other dependencies
    target_include_directories (librecad_tests PRIVATE
        $<TARGET_PROPERTY:librecad_lib,INCLUDE_DIRECTORIES>
                                ${SHARED_INCLUDES}
                                "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include"
                                # (shapelib include comes via SHARED_INCLUDES)
    )

    # Link Catch2 and other required libraries (e.g., Boost, Qt)
    target_link_libraries (librecad_tests PRIVATE
                           librecad_lib
                           Catch2::Catch2WithMain
                           Qt6::Core
                           Qt6::Gui
                           Qt6::Network
                           Qt6::PrintSupport
                           Qt6::Svg
                           Qt6::Widgets
    )

    # Enable C++17 for the test target (matching LibreCAD's standard)
    target_compile_features (librecad_tests PRIVATE cxx_std_17)
    # compiling time defines
    target_compile_definitions(librecad_tests PRIVATE BUILD_TESTS=1 DWGSUPPORT _USE_MATH_DEFINES LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}" LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata" LIBRECAD_TEST_TRANSLATION_DIR="${CMAKE_CURRENT_BINARY_DIR}")

    # GUI tests use the product's fixed sibling-helper resolution too. macOS
    # test executables are outside the application bundle; copy the real built
    # helper there rather than injecting a configurable command into the client.
    if(APPLE)
        add_custom_target(librecad_offset_test_helper
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:librecad_offset_worker>"
                "$<TARGET_FILE_DIR:librecad_tests>/$<TARGET_FILE_NAME:librecad_offset_worker>"
            DEPENDS librecad_offset_worker VERBATIM)
    else()
        add_custom_target(librecad_offset_test_helper DEPENDS librecad_offset_worker)
    endif()
    add_dependencies(librecad_tests librecad_offset_test_helper)

    add_executable(librecad_text_bidi_tests EXCLUDE_FROM_ALL
        ${LIBRECAD_TEST_SETTINGS_ISOLATION_SOURCE}
        ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE}
        librecad/src/lib/engine/document/entities/tests/text_bidi_regression_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textbidi_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_mtext_bidi_tests.cpp
        librecad/src/lib/engine/document/entities/tests/rs_text_bidi_tests.cpp)
    target_include_directories(librecad_text_bidi_tests PRIVATE
        ${SHARED_INCLUDES} $<TARGET_PROPERTY:librecad_lib,INCLUDE_DIRECTORIES>)
    target_link_libraries(librecad_text_bidi_tests PRIVATE
        librecad_lib Catch2::Catch2WithMain Qt6::Widgets)
    target_compile_features(librecad_text_bidi_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_text_bidi_tests PRIVATE
        DWGSUPPORT _USE_MATH_DEFINES
        LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

    # Exercise the shared algorithm without a GUI application or font database.
    add_executable(librecad_text_bidi_headless_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textbidi.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textbidi_tests.cpp)
    target_include_directories(librecad_text_bidi_headless_tests PRIVATE
        librecad/src/lib/engine/document/entities)
    target_link_libraries(librecad_text_bidi_headless_tests PRIVATE
        lcqtbidi Catch2::Catch2WithMain Qt6::Core)

    add_executable(librecad_text_document_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textdocument.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textdocument_tests.cpp)
    target_include_directories(librecad_text_document_tests PRIVATE
        librecad/src/lib/engine/document/entities)
    target_link_libraries(librecad_text_document_tests PRIVATE
        Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_text_document_tests PRIVATE cxx_std_17)
    set_target_properties(librecad_text_document_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    # Source convention conversion preserves raw syntax without a font backend.
    add_executable(librecad_text_source_codec_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textdocument.cpp
        librecad/src/lib/engine/document/entities/lc_textsourcecodec.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textsourcecodec_tests.cpp)
    target_include_directories(librecad_text_source_codec_tests PRIVATE
        librecad/src/lib/engine/document/entities)
    target_link_libraries(librecad_text_source_codec_tests PRIVATE
        Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_text_source_codec_tests PRIVATE cxx_std_17)
    set_target_properties(librecad_text_source_codec_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    # Owned-stage validation is independent of Qt and the font backend.
    add_executable(librecad_output_transaction_tests EXCLUDE_FROM_ALL
        libraries/libdxfrw/src/intern/dwg_dxf_output_transaction.cpp
        librecad/src/lib/filters/tests/dwg_dxf_output_transaction_tests.cpp)
    target_include_directories(librecad_output_transaction_tests PRIVATE
        libraries/libdxfrw/src)
    target_link_libraries(librecad_output_transaction_tests PRIVATE
        Catch2::Catch2WithMain)
    target_compile_features(librecad_output_transaction_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_output_transaction_tests PRIVATE
        LC_VERIFIED_STAGE_TEST_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    set_target_properties(librecad_output_transaction_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    # Raw embedded metadata retention is independent of Qt and the font backend.
    add_executable(librecad_embedded_text_xdata_tests EXCLUDE_FROM_ALL
        librecad/src/lib/filters/lc_embeddedtextxdata.cpp
        librecad/src/lib/filters/tests/lc_embeddedtextxdata_tests.cpp)
    target_include_directories(librecad_embedded_text_xdata_tests PRIVATE
        librecad/src/lib/filters libraries/libdxfrw/src)
    target_link_libraries(librecad_embedded_text_xdata_tests PRIVATE
        Catch2::Catch2WithMain)
    target_compile_features(librecad_embedded_text_xdata_tests PRIVATE cxx_std_17)
    set_target_properties(librecad_embedded_text_xdata_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    # Full-model metadata remains inert and independent of native wire/activation.
    add_executable(librecad_embedded_text_model_tests EXCLUDE_FROM_ALL
        librecad/src/lib/filters/lc_embeddedtextmodel.cpp
        librecad/src/lib/filters/lc_embeddedtextxdata.cpp
        librecad/src/lib/engine/document/entities/lc_textprofile.cpp
        librecad/src/lib/filters/tests/lc_embeddedtextmodel_tests.cpp)
    target_include_directories(librecad_embedded_text_model_tests PRIVATE
        librecad/src/lib/filters librecad/src/lib/engine/document/entities libraries/libdxfrw/src)
    target_link_libraries(librecad_embedded_text_model_tests PRIVATE
        Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_embedded_text_model_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_embedded_text_model_tests PRIVATE
        QT_USE_QSTRINGBUILDER LC_WITH_OPENTYPE=$<BOOL:${LIBRECAD_ENABLE_OPENTYPE}>)
    set_target_properties(librecad_embedded_text_model_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    # Profile metadata is inert and must not depend on font/backend availability.
    add_executable(librecad_text_profile_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textprofile.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textprofile_tests.cpp)
    target_include_directories(librecad_text_profile_tests PRIVATE
        librecad/src/lib/engine/document/entities)
    target_link_libraries(librecad_text_profile_tests PRIVATE
        Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_text_profile_tests PRIVATE cxx_std_17)
    set_target_properties(librecad_text_profile_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    add_executable(librecad_text_profile_binding_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textprofile.cpp
        librecad/src/lib/engine/document/entities/lc_textprofilebinding.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textprofilebinding_tests.cpp)
    target_include_directories(librecad_text_profile_binding_tests PRIVATE
        librecad/src/lib/engine/document/entities)
    target_link_libraries(librecad_text_profile_binding_tests PRIVATE
        Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_text_profile_binding_tests PRIVATE cxx_std_17)
    set_target_properties(librecad_text_profile_binding_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    # STYLE import provenance and edit authority are independent of rendering.
    add_executable(librecad_text_style_authority_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/rs_flags.cpp
        librecad/src/lib/engine/document/textstyles/lc_textstyle.cpp
        librecad/src/lib/engine/document/textstyles/lc_textstylelist.cpp
        librecad/src/lib/engine/document/entities/lc_textprofile.cpp
        librecad/src/lib/engine/document/entities/lc_textprofilebinding.cpp
        librecad/src/lib/filters/tests/lc_textstyle_authority_tests.cpp)
    target_include_directories(librecad_text_style_authority_tests PRIVATE
        librecad/src/lib/engine/document/textstyles
        librecad/src/lib/engine/document/entities librecad/src/lib/engine)
    target_link_libraries(librecad_text_style_authority_tests PRIVATE
        Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_text_style_authority_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_text_style_authority_tests PRIVATE
        QT_USE_QSTRINGBUILDER LC_WITH_OPENTYPE=$<BOOL:${LIBRECAD_ENABLE_OPENTYPE}>)
    set_target_properties(librecad_text_style_authority_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    # Isolate the allocation-failure injector from Catch and application code.
    add_executable(librecad_text_profile_binding_copy_failure_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textprofile.cpp
        librecad/src/lib/engine/document/entities/lc_textprofilebinding.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textprofilebinding_copy_failure_tests.cpp)
    target_include_directories(librecad_text_profile_binding_copy_failure_tests PRIVATE
        librecad/src/lib/engine/document/entities)
    target_link_libraries(librecad_text_profile_binding_copy_failure_tests PRIVATE Qt6::Core)
    target_compile_features(librecad_text_profile_binding_copy_failure_tests PRIVATE cxx_std_17)
    set_target_properties(librecad_text_profile_binding_copy_failure_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    add_executable(librecad_text_source_state_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textprofile.cpp
        librecad/src/lib/engine/document/entities/lc_textprofilebinding.cpp
        librecad/src/lib/engine/document/entities/lc_textentitystate.cpp
        librecad/src/lib/engine/document/entities/tests/rs_text_source_tests.cpp)
    target_include_directories(librecad_text_source_state_tests PRIVATE
        librecad/src/lib/engine/document/entities)
    target_link_libraries(librecad_text_source_state_tests PRIVATE
        Catch2::Catch2WithMain Qt6::Core)
    target_compile_definitions(librecad_text_source_state_tests PRIVATE LC_TEXT_STATE_ONLY=1)
    target_compile_features(librecad_text_source_state_tests PRIVATE cxx_std_17)
    set_target_properties(librecad_text_source_state_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    add_executable(librecad_text_runs_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textbidi.cpp
        librecad/src/lib/engine/document/entities/lc_textdocument.cpp
        librecad/src/lib/engine/document/entities/lc_textruns.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textruns_tests.cpp)
    target_include_directories(librecad_text_runs_tests PRIVATE
        librecad/src/lib/engine/document/entities)
    target_link_libraries(librecad_text_runs_tests PRIVATE
        lcqtbidi Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_text_runs_tests PRIVATE cxx_std_17)
    set_target_properties(librecad_text_runs_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    add_executable(librecad_text_runs_shaping_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textbidi.cpp
        librecad/src/lib/engine/document/entities/lc_textdocument.cpp
        librecad/src/lib/engine/document/entities/lc_textruns.cpp
        librecad/src/lib/engine/document/entities/lc_textshaper.cpp
        librecad/src/lib/engine/document/fonts/lc_opentypefont.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textruns_shaping_tests.cpp)
    target_include_directories(librecad_text_runs_shaping_tests PRIVATE
        librecad/src/lib/engine/document/entities
        librecad/src/lib/engine/document/fonts)
    target_link_libraries(librecad_text_runs_shaping_tests PRIVATE
        lcqtbidi LibreCAD::OpenType Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_text_runs_shaping_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_text_runs_shaping_tests PRIVATE
        LC_OPENTYPE_TEST_FONT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/librecad/support/fonts/opentype/amiri-1.003/Amiri-Regular.ttf")
    set_target_properties(librecad_text_runs_shaping_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    add_executable(librecad_text_layout_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/lc_textbidi.cpp
        librecad/src/lib/engine/document/entities/lc_textdocument.cpp
        librecad/src/lib/engine/document/entities/lc_textruns.cpp
        librecad/src/lib/engine/document/entities/lc_textshaper.cpp
        librecad/src/lib/engine/document/entities/lc_textlayout.cpp
        librecad/src/lib/engine/document/fonts/lc_opentypefont.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textlayout_tests.cpp)
    target_include_directories(librecad_text_layout_tests PRIVATE
        librecad/src/lib/engine/document/entities
        librecad/src/lib/engine/document/fonts)
    target_link_libraries(librecad_text_layout_tests PRIVATE
        lcqtbidi LibreCAD::OpenType Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_text_layout_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_text_layout_tests PRIVATE
        LC_OPENTYPE_TEST_FONT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/librecad/support/fonts/opentype/amiri-1.003/Amiri-Regular.ttf")
    set_target_properties(librecad_text_layout_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    # Native shaping and outline extraction must not require QGuiApplication,
    # the platform font database, or the full application library.
    add_executable(librecad_text_shaper_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/fonts/lc_opentypefont.cpp
        librecad/src/lib/engine/document/entities/lc_textshaper.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textshaper_tests.cpp)
    target_include_directories(librecad_text_shaper_tests PRIVATE
        librecad/src/lib/engine/document/fonts
        librecad/src/lib/engine/document/entities)
    target_link_libraries(librecad_text_shaper_tests PRIVATE
        LibreCAD::OpenType Catch2::Catch2WithMain Qt6::Core)
    target_compile_features(librecad_text_shaper_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_text_shaper_tests PRIVATE
        LC_OPENTYPE_TEST_FONT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/librecad/support/fonts/opentype/amiri-1.003/Amiri-Regular.ttf")
    set_target_properties(librecad_text_shaper_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    find_package(Threads REQUIRED)
    add_executable(librecad_text_font_registry_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/fonts/lc_opentypefont.cpp
        librecad/src/lib/engine/document/fonts/lc_textfontregistry.cpp
        librecad/src/lib/engine/document/entities/tests/lc_textfontregistry_tests.cpp)
    target_include_directories(librecad_text_font_registry_tests PRIVATE
        librecad/src/lib/engine/document/fonts)
    target_link_libraries(librecad_text_font_registry_tests PRIVATE
        LibreCAD::OpenType Catch2::Catch2WithMain Qt6::Core Threads::Threads)
    target_compile_features(librecad_text_font_registry_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_text_font_registry_tests PRIVATE
        LC_OPENTYPE_TEST_FONT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/librecad/support/fonts/opentype/amiri-1.003/Amiri-Regular.ttf")
    set_target_properties(librecad_text_font_registry_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

    set(LIBRECAD_TEXT_FOUNDATION_TARGETS
        librecad_text_bidi_headless_tests
        librecad_text_document_tests
        librecad_text_source_codec_tests
        librecad_output_transaction_tests
        librecad_embedded_text_xdata_tests
        librecad_embedded_text_model_tests
        librecad_text_profile_tests
        librecad_text_profile_binding_tests
        librecad_text_style_authority_tests
        librecad_text_profile_binding_copy_failure_tests
        librecad_text_source_state_tests
        librecad_text_runs_tests
        librecad_text_runs_shaping_tests
        librecad_text_layout_tests
        librecad_text_shaper_tests
        librecad_text_font_registry_tests)
    add_custom_target(librecad_text_foundation_tests
        DEPENDS ${LIBRECAD_TEXT_FOUNDATION_TARGETS})
    if(LIBRECAD_REGISTER_TEXT_FOUNDATION_TESTS)
        foreach(test_target IN LISTS LIBRECAD_TEXT_FOUNDATION_TARGETS)
            add_test(NAME ${test_target} COMMAND ${test_target})
            set_tests_properties(${test_target} PROPERTIES
                LABELS text-foundation TIMEOUT 120)
        endforeach()
    endif()

    add_executable(librecad_bidi_conformance EXCLUDE_FROM_ALL
        libraries/qtbidi/tests/unicode_conformance.cpp)
    target_include_directories(librecad_bidi_conformance PRIVATE libraries/qtbidi)
    target_link_libraries(librecad_bidi_conformance PRIVATE lcqtbidi Qt6::Core)

    # Keep a small structural DWG/DXF lane for the incremental implementation
    # loop. The complete target remains the milestone and release gate; this
    # target avoids recompiling unrelated test translation units for focused
    # parser and writer changes.
    set(LIBRECAD_FAST_TEST_SOURCES
        librecad/src/lib/filters/tests/dwg_buffer_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_decompress18_tests.cpp
        librecad/src/lib/filters/tests/dwg_entity_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/lc_attrib_embedded_mtext_dwg_tests.cpp
        librecad/src/lib/filters/tests/dwg_header_app_vars_tests.cpp
        librecad/src/lib/filters/tests/dwg_header_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_handseed_tests.cpp
        librecad/src/lib/filters/tests/dwg_object_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_object_frame_tests.cpp
        librecad/src/lib/filters/tests/dwg_safety_tests.cpp
        librecad/src/lib/filters/tests/dxf_attribute_tests.cpp
        librecad/src/lib/filters/tests/dxf_object_tests.cpp
        librecad/src/lib/filters/tests/dxf_roundtrip_tests.cpp
        librecad/src/lib/filters/tests/dxf_string_codec_tests.cpp
        librecad/src/lib/filters/tests/eed_tests.cpp
        librecad/src/lib/filters/tests/entity_metadata_tests.cpp
        librecad/src/lib/filters/tests/mleader_dxf_context_tests.cpp
        librecad/src/lib/filters/tests/i18n_caret_nfc_tests.cpp
        librecad/src/lib/filters/tests/i18n_codec_tests.cpp
        librecad/src/lib/filters/tests/datastorage_tests.cpp
        librecad/src/main/tests/lc_consolesvgexporttests.cpp
        librecad/src/lib/filters/tests/lc_export_commit_tests.cpp
        librecad/src/lib/filters/tests/lc_attribute_export_tests.cpp
    )
    qt_add_executable(librecad_fast_tests
        EXCLUDE_FROM_ALL
        ${MAIN_SOURCES}
        ${LIBRECAD_TEST_SETTINGS_ISOLATION_SOURCE}
        ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE}
        ${LIBRECAD_FAST_TEST_SOURCES}
    )
    target_include_directories(librecad_fast_tests PRIVATE ${SHARED_INCLUDES})
    target_link_libraries(librecad_fast_tests PRIVATE
                           librecad_lib
                           Catch2::Catch2WithMain
                           Qt6::Core
                           Qt6::Gui
                           Qt6::Network
                           Qt6::PrintSupport
                           Qt6::Svg
                           Qt6::Widgets
    )
    target_compile_features(librecad_fast_tests PRIVATE cxx_std_17)
    if (MSVC)
        target_compile_options(librecad_fast_tests PRIVATE /bigobj)
    endif ()
    target_compile_definitions(librecad_fast_tests PRIVATE
        BUILD_TESTS=1
        DWGSUPPORT
        _USE_MATH_DEFINES
        LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata"
    )

    # Keep per-format micro lanes for implementation work. They share the
    # already-built library and Catch2 runtime, and compile only the test
    # translation units for the changed format. These tests do not exercise
    # application startup or console commands, so they must not pull in
    # MAIN_SOURCES and its UI/resource compilation cost.
    set(LIBRECAD_DWG_FAST_TEST_SOURCES
        librecad/src/lib/filters/tests/lc_offsetcurve_eed_packet_tests.cpp
        librecad/src/lib/filters/tests/dwg_buffer_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_decompress18_tests.cpp
        librecad/src/lib/filters/tests/dwg_entity_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/lc_attrib_embedded_mtext_dwg_tests.cpp
        librecad/src/lib/filters/tests/dwg_header_app_vars_tests.cpp
        librecad/src/lib/filters/tests/dwg_header_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_handseed_tests.cpp
        librecad/src/lib/filters/tests/dwg_object_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_object_frame_tests.cpp
        librecad/src/lib/filters/tests/dwg_safety_tests.cpp
        librecad/src/lib/filters/tests/eed_tests.cpp
        librecad/src/lib/filters/tests/datastorage_tests.cpp
        librecad/src/lib/filters/tests/lc_export_commit_tests.cpp
        librecad/src/lib/filters/tests/lc_mpolygon_dwg_tests.cpp
    )
    add_executable(librecad_dwg_fast_tests
        EXCLUDE_FROM_ALL
        ${LIBRECAD_TEST_SETTINGS_ISOLATION_SOURCE}
        ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE}
        ${LIBRECAD_TEST_TEMP_DIRECTORY_TEST_SOURCE}
        ${LIBRECAD_DWG_FAST_TEST_SOURCES}
    )
    set_target_properties(librecad_dwg_fast_tests PROPERTIES
        AUTOMOC OFF
        AUTOUIC OFF
        AUTORCC OFF
    )
    target_include_directories(librecad_dwg_fast_tests PRIVATE ${SHARED_INCLUDES})
    target_link_libraries(librecad_dwg_fast_tests PRIVATE
                           librecad_lib
                           Catch2::Catch2WithMain
                           Qt6::Core
                           Qt6::Gui
                           Qt6::Network
                           Qt6::PrintSupport
                           Qt6::Svg
                           Qt6::Widgets
    )
    target_compile_features(librecad_dwg_fast_tests PRIVATE cxx_std_17)
    if (MSVC)
        target_compile_options(librecad_dwg_fast_tests PRIVATE /bigobj)
    endif ()
    target_compile_definitions(librecad_dwg_fast_tests PRIVATE
        BUILD_TESTS=1
        DWGSUPPORT
        _USE_MATH_DEFINES
        LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata"
    )

    # Keep the large writer smoke translation unit isolated. Writer framing
    # checks remain available without rebuilding the complete test executable.
    add_executable(librecad_dwg_write_fast_tests
        EXCLUDE_FROM_ALL
        ${LIBRECAD_TEST_SETTINGS_ISOLATION_SOURCE}
        ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE}
        librecad/src/lib/filters/tests/dwg_write_smoke_tests.cpp
    )
    set_target_properties(librecad_dwg_write_fast_tests PROPERTIES
        AUTOMOC OFF
        AUTOUIC OFF
        AUTORCC OFF
    )
    target_include_directories(librecad_dwg_write_fast_tests PRIVATE ${SHARED_INCLUDES})
    target_link_libraries(librecad_dwg_write_fast_tests PRIVATE
                           librecad_lib
                           Catch2::Catch2WithMain
                           Qt6::Core
                           Qt6::Gui
                           Qt6::Network
                           Qt6::PrintSupport
                           Qt6::Svg
                           Qt6::Widgets
    )
    target_compile_features(librecad_dwg_write_fast_tests PRIVATE cxx_std_17)
    if (MSVC)
        target_compile_options(librecad_dwg_write_fast_tests PRIVATE /bigobj)
    endif ()
    target_compile_definitions(librecad_dwg_write_fast_tests PRIVATE
        BUILD_TESTS=1
        DWGSUPPORT
        _USE_MATH_DEFINES
        LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata"
    )

    set(LIBRECAD_DXF_FAST_TEST_SOURCES
        librecad/src/lib/filters/tests/dxf_xdata_codec_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_entitytype_coverage_tests.cpp
        librecad/src/lib/engine/document/linetypes/tests/lc_linfile_tests.cpp
        librecad/src/lib/engine/document/linetypes/tests/lc_linetypelist_tests.cpp
        librecad/src/lib/filters/tests/dxf_attribute_tests.cpp
        librecad/src/lib/filters/tests/dxf_object_tests.cpp
        librecad/src/lib/filters/tests/dxf_roundtrip_tests.cpp
        librecad/src/lib/filters/tests/dxf_string_codec_tests.cpp
        librecad/src/lib/filters/tests/entity_metadata_tests.cpp
        librecad/src/lib/filters/tests/lc_attribute_export_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_r2007_codepage_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_pre2007_codepage_tests.cpp
        librecad/src/lib/filters/tests/dxf_legacy_name_reference_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_reopen_dwg_export_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_shape_name_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_appid_registration_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_xdata_appid_tests.cpp
        librecad/src/lib/filters/tests/lc_hatch_angle_units_tests.cpp
        librecad/src/lib/filters/tests/lc_hatch_export_tests.cpp
        librecad/src/lib/filters/tests/lc_mpolygon_dxf_tests.cpp
        librecad/src/lib/filters/tests/lc_hatch_closed_spline_export_tests.cpp
        librecad/src/lib/filters/tests/lc_hatch_periodic_quadratic_tests.cpp
        librecad/src/lib/filters/tests/mleader_dxf_context_tests.cpp
    )
    add_executable(librecad_dxf_fast_tests
        EXCLUDE_FROM_ALL
        ${LIBRECAD_TEST_SETTINGS_ISOLATION_SOURCE}
        ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE}
        ${LIBRECAD_TEST_TEMP_DIRECTORY_TEST_SOURCE}
        ${LIBRECAD_DXF_FAST_TEST_SOURCES}
    )
    set_target_properties(librecad_dxf_fast_tests PROPERTIES
        AUTOMOC OFF
        AUTOUIC OFF
        AUTORCC OFF
    )
    target_include_directories(librecad_dxf_fast_tests PRIVATE ${SHARED_INCLUDES})
    target_link_libraries(librecad_dxf_fast_tests PRIVATE
                           librecad_lib
                           Catch2::Catch2WithMain
                           Qt6::Core
                           Qt6::Gui
                           Qt6::Network
                           Qt6::PrintSupport
                           Qt6::Svg
                           Qt6::Widgets
    )
    target_compile_features(librecad_dxf_fast_tests PRIVATE cxx_std_17)
    if (MSVC)
        target_compile_options(librecad_dxf_fast_tests PRIVATE /bigobj)
    endif ()
    target_compile_definitions(librecad_dxf_fast_tests PRIVATE
        BUILD_TESTS=1
        DWGSUPPORT
        _USE_MATH_DEFINES
        LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata"
    )
    add_dependencies(librecad_dxf_fast_tests librecad_offset_test_helper)
    add_dependencies(librecad_dwg_fast_tests librecad_offset_test_helper)

    # Compile the two initializers once for the focused tests. Include both
    # objects directly so the linker cannot skip an unreferenced listener.
    add_library(librecad_micro_test_isolation OBJECT EXCLUDE_FROM_ALL
        ${LIBRECAD_TEST_SETTINGS_ISOLATION_SOURCE}
        ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE})
    set_target_properties(librecad_micro_test_isolation PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_link_libraries(librecad_micro_test_isolation PRIVATE Qt6::Core Catch2::Catch2)

    # Compile the Qt resources once, only for focused tests that need them.
    # Link the objects directly so their registration runs in every consumer.
    add_library(librecad_micro_test_resources OBJECT EXCLUDE_FROM_ALL ${LIBRECAD_RES})
    set_target_properties(librecad_micro_test_resources PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC ON)
    target_link_libraries(librecad_micro_test_resources PRIVATE Qt6::Core)
    if (MSVC)
        target_compile_options(librecad_micro_test_resources PRIVATE /bigobj)
    endif ()

    # Build one LibreCAD-linked test translation unit at a time for the
    # incremental loop. The grouped DWG/DXF targets remain useful for family
    # checkpoints, but a focused source edit should not recompile its sibling
    # tests merely to validate one selector.
    function(add_librecad_filter_micro_test target source)
        add_executable(${target}
            EXCLUDE_FROM_ALL
            $<TARGET_OBJECTS:librecad_micro_test_isolation>
            "${source}"
        )
        configure_librecad_micro_test(${target})
    endfunction()

    function(configure_librecad_micro_test target)
        set_target_properties(${target} PROPERTIES
            AUTOMOC OFF
            AUTOUIC OFF
            AUTORCC OFF
        )
        target_include_directories(${target} PRIVATE ${SHARED_INCLUDES})
        target_link_libraries(${target} PRIVATE
                               librecad_lib
                               Catch2::Catch2WithMain
                               Qt6::Core
                               Qt6::Gui
                               Qt6::Network
                               Qt6::PrintSupport
                               Qt6::Svg
                               Qt6::Widgets
        )
        target_compile_features(${target} PRIVATE cxx_std_17)
        if (MSVC)
            target_compile_options(${target} PRIVATE /bigobj)
        endif ()
        target_compile_definitions(${target} PRIVATE
            BUILD_TESTS=1
            DWGSUPPORT
            _USE_MATH_DEFINES
            LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
            LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata"
        )
    endfunction()

    # Keep the same cases in the action and standalone runners, but compile
    # each shared translation unit only once. Each runner needs just its own cases.
    add_library(librecad_offsetcurve_test_cases OBJECT EXCLUDE_FROM_ALL
        librecad/src/lib/modification/tests/rs_modification_offsetcurve_tests.cpp)
    configure_librecad_micro_test(librecad_offsetcurve_test_cases)
    add_library(librecad_entity_replace_test_cases OBJECT EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/tests/rs_entitycontainer_replace_tests.cpp)
    configure_librecad_micro_test(librecad_entity_replace_test_cases)

    add_librecad_filter_micro_test(
        librecad_offset_source_preparation_tests
        librecad/src/lib/modification/tests/rs_modification_offsetcurveagain_tests.cpp)
    target_sources(librecad_offset_source_preparation_tests PRIVATE
        $<TARGET_OBJECTS:librecad_offsetcurve_test_cases>
        librecad/src/lib/modification/tests/rs_modification_offset_tests.cpp)

    add_librecad_filter_micro_test(
        librecad_offset_adapter_tests
        librecad/src/lib/filters/tests/lc_offsetcurve_adapter_tests.cpp)
    add_dependencies(librecad_offset_adapter_tests librecad_offset_test_helper)
    add_library(librecad_offset_external_import_plugin MODULE
        librecad/src/plugins/tests/external/offsetcurve_import_plugin.cpp)
    set_target_properties(librecad_offset_external_import_plugin PROPERTIES
        AUTOMOC ON
        AUTOUIC OFF
        AUTORCC OFF
    )
    target_include_directories(librecad_offset_external_import_plugin PRIVATE
        librecad/src/plugins)
    target_link_libraries(librecad_offset_external_import_plugin PRIVATE
        Qt6::Core
        Qt6::Widgets
    )
    target_compile_features(librecad_offset_external_import_plugin PRIVATE cxx_std_17)

    add_librecad_filter_micro_test(
        librecad_offset_external_plugin_tests
        librecad/src/plugins/tests/doc_plugin_offsetcurve_tests.cpp)
    target_compile_definitions(librecad_offset_external_plugin_tests PRIVATE
        LC_OFFSETCURVE_EXTERNAL_PLUGIN_PATH="$<TARGET_FILE:librecad_offset_external_import_plugin>"
    )
    add_dependencies(librecad_offset_external_plugin_tests
        librecad_offset_external_import_plugin
        librecad_offset_test_helper)
    target_compile_definitions(librecad_tests PRIVATE
        LC_OFFSETCURVE_EXTERNAL_PLUGIN_PATH="$<TARGET_FILE:librecad_offset_external_import_plugin>"
    )
    add_dependencies(librecad_tests librecad_offset_external_import_plugin)

    add_librecad_filter_micro_test(
        librecad_offset_worker_probe_tests
        librecad/src/lib/engine/document/entities/tests/lc_offsetworkerprobe_tests.cpp)
    target_include_directories(librecad_offset_worker_probe_tests PRIVATE
        librecad/src/lib/offset_worker)
    add_librecad_filter_micro_test(
        librecad_offset_worker_request_tests
        librecad/src/lib/offset_worker/tests/lc_offsetworkerrequest_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_offset_native_edit_tests
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_edit_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_offset_creation_publication_tests
        librecad/src/lib/engine/document/entities/tests/lc_offsetcreationpublication_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_offset_properties_dialog_tests
        librecad/src/ui/dialogs/entity/tests/lc_offsetcurve_propertiesdialog_tests.cpp)
    target_sources(librecad_offset_properties_dialog_tests PRIVATE
        librecad/src/ui/dialogs/entity/tests/lc_offsetcurve_sourcepicker_tests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_offsetcurve_sourcereplacement_tests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_offsetcurve_sourcewatch_tests.cpp)
    target_include_directories(librecad_offset_properties_dialog_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include"
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include_$<CONFIG>")
    target_sources(librecad_offset_properties_dialog_tests PRIVATE $<TARGET_OBJECTS:librecad_micro_test_resources>)
    add_dependencies(librecad_offset_properties_dialog_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_offset_properties_sheet_tests
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_offsetcurve_properties_tests.cpp)
    target_sources(librecad_offset_properties_sheet_tests PRIVATE
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_offsetcurve_properties_async_tests.cpp)
    target_include_directories(librecad_offset_properties_sheet_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include"
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include_$<CONFIG>")
    target_sources(librecad_offset_properties_sheet_tests PRIVATE $<TARGET_OBJECTS:librecad_micro_test_resources>)
    add_dependencies(librecad_offset_properties_sheet_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_offset_grip_tests
        librecad/src/actions/drawing/tests/lc_offsetcurve_drag_tests.cpp)
    target_include_directories(librecad_offset_grip_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include"
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include_$<CONFIG>")
    target_sources(librecad_offset_grip_tests PRIVATE $<TARGET_OBJECTS:librecad_micro_test_resources>)
    add_dependencies(librecad_offset_grip_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_offset_update_source_tests
        librecad/src/actions/drawing/modify/tests/lc_action_offsetcurve_source_tests.cpp)
    target_include_directories(librecad_offset_update_source_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include"
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include_$<CONFIG>")
    target_sources(librecad_offset_update_source_tests PRIVATE $<TARGET_OBJECTS:librecad_micro_test_resources>)
    add_dependencies(librecad_offset_update_source_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_offset_creation_action_tests
        librecad/src/actions/drawing/modify/tests/lc_action_modify_offset_tests.cpp)
    target_include_directories(librecad_offset_creation_action_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include"
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include_$<CONFIG>")
    target_sources(librecad_offset_creation_action_tests PRIVATE
        librecad/src/actions/drawing/modify/tests/lc_action_modify_offset_view_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcurve_enable_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetmatrixtests.cpp
        librecad/src/lib/creation/tests/lc_offsetcurve_action_dispatch_tests.cpp
        $<TARGET_OBJECTS:librecad_offsetcurve_test_cases>
        librecad/src/lib/modification/tests/lc_copy_insert_transform_tests.cpp
        librecad/src/lib/modification/tests/lc_copy_insert_staging_tests.cpp
        librecad/src/lib/modification/tests/lc_copy_insert_preflight_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_insert_transform_tests.cpp
        $<TARGET_OBJECTS:librecad_entity_replace_test_cases>
        librecad/src/actions/drawing/edit/tests/lc_action_paste_refusal_tests.cpp
        librecad/src/actions/dock_widgets/library/tests/lc_action_block_library_insert_import_tests.cpp
        librecad/src/ui/dock_widgets/library_widget/tests/qg_librarywidget_thumbnail_tests.cpp
        librecad/src/ui/dock_widgets/library_widget/tests/qg_librarywidget_layout_tests.cpp
        $<TARGET_OBJECTS:librecad_micro_test_resources>)
    add_dependencies(librecad_offset_creation_action_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_offset_source_persistence_tests
        librecad/src/lib/filters/tests/lc_offsetcurve_source_actions_persistence_tests.cpp)
    target_sources(librecad_offset_source_persistence_tests PRIVATE
        librecad/src/lib/filters/tests/lc_offsetcurve_source_trim_persistence_tests.cpp)
    target_include_directories(librecad_offset_source_persistence_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include"
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include_$<CONFIG>")
    target_sources(librecad_offset_source_persistence_tests PRIVATE $<TARGET_OBJECTS:librecad_micro_test_resources>)
    add_dependencies(librecad_offset_source_persistence_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_offset_trim_tests
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_action_tests.cpp)
    target_sources(librecad_offset_trim_tests PRIVATE
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_action_retention_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_parabola_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_typedsource_tests.cpp
        librecad/src/actions/drawing/modify/tests/lc_offsetcachetrim_worker_tests.cpp)
    target_sources(librecad_offset_trim_tests PRIVATE
        librecad/src/lib/modification/tests/lc_offsetcachetrim_tests.cpp
        librecad/src/lib/modification/tests/lc_offsetcachetrim_component_tests.cpp
        $<TARGET_OBJECTS:librecad_micro_test_resources>)
    target_include_directories(librecad_offset_trim_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include"
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include_$<CONFIG>")
    add_dependencies(librecad_offset_trim_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_offset_worker_edit_tests
        librecad/src/lib/offset_worker/tests/lc_offsetworkeredit_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_offset_worker_kernel_tests
        librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_tests.cpp)
    target_sources(librecad_offset_worker_kernel_tests PRIVATE
        librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_source_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_cachevalidation_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_splineseam_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_splinetangent_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_rationaltangent_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_conic_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_polyline_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerkernel_splinecache_tests.cpp)
    target_sources(librecad_offset_worker_kernel_tests PRIVATE
        librecad/src/lib/offset_worker/lc_offsetworkerkernel.cpp)
    add_librecad_filter_micro_test(
        librecad_offset_worker_result_tests
        librecad/src/lib/offset_worker/tests/lc_offsetworkerresult_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_offset_worker_process_tests
        librecad/src/lib/offset_worker/tests/lc_offsetworkerprocess_tests.cpp)
    target_compile_definitions(librecad_offset_worker_process_tests PRIVATE
        LIBRECAD_OFFSET_HELPER_PATH="$<TARGET_FILE:librecad_offset_worker>")
    add_dependencies(librecad_offset_worker_process_tests librecad_offset_worker)

    # AppRun needs a separate QApplication for the view. The worker client
    # suite creates a QCoreApplication and runs in its own process.
    add_librecad_filter_micro_test(librecad_appimage_view_tests
        librecad/src/actions/drawing/modify/tests/lc_action_modify_offset_view_tests.cpp)
    add_dependencies(librecad_appimage_view_tests librecad_offset_test_helper)

    # Only the full client suite needs the six additional translation units below.
    foreach(client IN ITEMS librecad_appimage_worker_tests librecad_offset_worker_client_tests)
        add_librecad_filter_micro_test(${client}
            librecad/src/lib/offset_worker/tests/lc_offsetworkerclient_tests.cpp)
        set_target_properties(${client} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:librecad>")
        add_dependencies(${client} librecad_offset_worker)
    endforeach()
    add_dependencies(librecad_appimage_worker_tests librecad_appimage_view_tests)
    target_sources(librecad_offset_worker_client_tests PRIVATE
        librecad/src/lib/offset_worker/tests/lc_offsetworkerclient_polyline_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerclient_precision_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerclient_typedsource_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerclient_typedcache_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerclient_parabola_tests.cpp
        librecad/src/lib/offset_worker/tests/lc_offsetworkerclient_conic_tests.cpp)
    # Fault fixtures live outside the app bundle and cannot replace/install the
    # real helper, including when CTest runs the normal process lane in parallel.
    add_executable(librecad_offset_worker_fault_fixture EXCLUDE_FROM_ALL
        librecad/src/lib/offset_worker/tests/lc_offsetworkerfaultfixture.cpp)
    target_include_directories(librecad_offset_worker_fault_fixture PRIVATE ${SHARED_INCLUDES})
    target_compile_features(librecad_offset_worker_fault_fixture PRIVATE cxx_std_17)
    target_compile_definitions(librecad_offset_worker_fault_fixture PRIVATE DWGSUPPORT _USE_MATH_DEFINES)
    target_link_libraries(librecad_offset_worker_fault_fixture PRIVATE librecad_lib
        Qt6::Core Qt6::Widgets Qt6::Gui Qt6::PrintSupport Qt6::Svg Qt6::Network)
    if(APPLE)
        # The fault suite starts dozens of helpers. Keep unused application code out of each launch.
        target_link_options(librecad_offset_worker_fault_fixture PRIVATE "LINKER:-dead_strip")
    endif()
    set_target_properties(librecad_offset_worker_fault_fixture PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF OUTPUT_NAME LibreCADOffsetWorker
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/native-offset-fault-tests")
    add_librecad_filter_micro_test(
        librecad_offset_worker_fault_tests
        librecad/src/lib/offset_worker/tests/lc_offsetworkerfault_tests.cpp)
    set_target_properties(librecad_offset_worker_fault_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/native-offset-fault-tests")
    add_dependencies(librecad_offset_worker_fault_tests librecad_offset_worker_fault_fixture)
    # Geometry-entry timeout qualification uses the same main/kernel, with its
    # nonreturning Generate loop compiled ONLY into this uninstalled test helper.
    # Its fixed sibling name is isolated from both the product and fault lanes.
    add_executable(librecad_offset_worker_geometry_timeout_fixture EXCLUDE_FROM_ALL
        librecad/src/lib/offset_worker/lc_offsetworkerkernel.cpp
        librecad/src/lib/offset_worker/lc_offsetworkermain.cpp)
    target_include_directories(librecad_offset_worker_geometry_timeout_fixture PRIVATE ${SHARED_INCLUDES})
    target_compile_features(librecad_offset_worker_geometry_timeout_fixture PRIVATE cxx_std_17)
    target_compile_definitions(librecad_offset_worker_geometry_timeout_fixture PRIVATE
        DWGSUPPORT _USE_MATH_DEFINES LC_OFFSET_WORKER_GEOMETRY_TIMEOUT_TEST_ONLY=1)
    target_link_libraries(librecad_offset_worker_geometry_timeout_fixture PRIVATE librecad_lib
        Qt6::Core Qt6::Widgets Qt6::Gui Qt6::PrintSupport Qt6::Svg Qt6::Network)
    set_target_properties(librecad_offset_worker_geometry_timeout_fixture PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF OUTPUT_NAME LibreCADOffsetWorker
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/native-offset-geometry-timeout-tests")
    add_librecad_filter_micro_test(
        librecad_offset_worker_geometry_timeout_tests
        librecad/src/lib/offset_worker/tests/lc_offsetworkergeometrytimeout_tests.cpp)
    set_target_properties(librecad_offset_worker_geometry_timeout_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/native-offset-geometry-timeout-tests")
    add_dependencies(librecad_offset_worker_geometry_timeout_tests librecad_offset_worker_geometry_timeout_fixture)
    if(LIBRECAD_REGISTER_OFFSET_WORKER_TESTS)
        foreach(kind request result kernel process fault geometry_timeout)
            set(worker_filter "[lc-offsetcurve]")
            if(kind STREQUAL "process")
                set(worker_filter "[lc-offsetcurve]~[ordinary]")
            endif()
            add_test(NAME offset_worker_${kind}
                COMMAND librecad_offset_worker_${kind}_tests "${worker_filter}")
            set_tests_properties(offset_worker_${kind} PROPERTIES
                TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        endforeach()
        # The process-framing suite launches hundreds of isolated helpers;
        # allow slower Windows runners to finish the full bounded matrix.
        set_tests_properties(offset_worker_process PROPERTIES TIMEOUT 600)
        # The complete kernel matrix is intentionally broad and takes several
        # minutes in Release; keep CTest's timeout above its full-suite runtime.
        set_tests_properties(offset_worker_kernel PROPERTIES TIMEOUT 1800)
        # File-lane client coverage is split into deterministic shards so each
        # process gets its own bounded watchdog without dropping matrix cases.
        set(worker_client_tests)
        foreach(shard RANGE 0 7)
            set(test_name offset_worker_client_${shard})
            list(APPEND worker_client_tests ${test_name})
            add_test(NAME ${test_name}
                COMMAND librecad_offset_worker_client_tests "[lc-offsetcurve][worker-client]~[hyperbola-cusp-persistence]~[parabola-permutation-persistence]~[parabola-profile-matrix]"
                    --order lex --shard-count 8 --shard-index ${shard})
            set_tests_properties(${test_name} PROPERTIES TIMEOUT 960
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LC_OFFSET_CLIENT_TEST_TIMEOUT_MS=900000")
        endforeach()
        set(worker_client_matrix_tests)
        foreach(matrix_tag IN ITEMS parabola-permutation-persistence parabola-profile-matrix)
            set(test_name offset_worker_client_${matrix_tag})
            list(APPEND worker_client_matrix_tests ${test_name})
            add_test(NAME ${test_name}
                COMMAND librecad_offset_worker_client_tests "[${matrix_tag}]")
            set_tests_properties(${test_name} PROPERTIES TIMEOUT 960
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LC_OFFSET_CLIENT_TEST_TIMEOUT_MS=900000")
        endforeach()
        set(worker_client_hyperbola_cusp_tests)
        foreach(shard RANGE 0 19)
            set(test_name offset_worker_client_hyperbola_cusp_${shard})
            list(APPEND worker_client_hyperbola_cusp_tests ${test_name})
            add_test(NAME ${test_name}
                COMMAND librecad_offset_worker_client_tests "[hyperbola-cusp-persistence]")
            set_tests_properties(${test_name} PROPERTIES TIMEOUT 960
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LC_OFFSET_CLIENT_TEST_TIMEOUT_MS=900000;LC_OFFSET_CLIENT_HYPERBOLA_CUSP_SHARD=${shard}")
        endforeach()
        add_test(NAME offset_worker_process_ordinary
            COMMAND librecad_offset_worker_process_tests "[lc-offsetcurve][ordinary]")
        set_tests_properties(offset_worker_process_ordinary PROPERTIES
            TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen" RUN_SERIAL TRUE)
        set_tests_properties(offset_worker_process ${worker_client_tests} ${worker_client_matrix_tests} ${worker_client_hyperbola_cusp_tests} offset_worker_fault offset_worker_geometry_timeout
            PROPERTIES RUN_SERIAL TRUE)
    endif()
    set(LIBRECAD_OFFSET_EXTERNAL_TEST_HELPER "" CACHE FILEPATH
        "Additional built offset helper to qualify (tests only, never a product command)")
    if(LIBRECAD_OFFSET_EXTERNAL_TEST_HELPER)
        add_librecad_filter_micro_test(
            librecad_offset_worker_external_process_tests
            librecad/src/lib/offset_worker/tests/lc_offsetworkerprocess_tests.cpp)
        target_compile_definitions(librecad_offset_worker_external_process_tests PRIVATE
            LIBRECAD_OFFSET_HELPER_PATH="${LIBRECAD_OFFSET_EXTERNAL_TEST_HELPER}")
    endif()
    add_librecad_filter_micro_test(
        librecad_offset_persistence_tests
        librecad/src/lib/filters/tests/lc_offsetcurve_persistence_tests.cpp)
    add_dependencies(librecad_offset_persistence_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_offset_hostilefile_tests
        librecad/src/lib/filters/tests/lc_offsetcurve_hostilefile_tests.cpp)
    target_sources(librecad_offset_hostilefile_tests PRIVATE
        ${LIBRECAD_OFFSET_IMPORT_TEST_SOURCES})
    add_dependencies(librecad_offset_hostilefile_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_offset_matrix_tests
        librecad/src/lib/filters/tests/lc_offsetcurve_matrix_tests.cpp)
    add_dependencies(librecad_offset_matrix_tests librecad_offset_test_helper)
    add_librecad_filter_micro_test(
        librecad_xdata_appid_tests
        librecad/src/lib/filters/tests/lc_dxf_xdata_appid_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_xdata_codec_tests
        librecad/src/lib/filters/tests/dxf_xdata_codec_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_eed_packet_tests
        librecad/src/lib/filters/tests/lc_offsetcurve_eed_packet_tests.cpp)

    add_librecad_filter_micro_test(
        librecad_text_source_tests
        librecad/src/lib/engine/document/entities/tests/rs_text_source_tests.cpp)
    target_sources(librecad_text_source_tests PRIVATE
        librecad/src/lib/engine/document/entities/tests/rs_text_retained_tests.cpp)

    add_librecad_filter_micro_test(
        librecad_filter_writer_lifetime_tests
        librecad/src/lib/filters/tests/lc_filter_writer_lifetime_tests.cpp)

    add_librecad_filter_micro_test(
        librecad_entity_pen_inheritance_tests
        librecad/src/lib/engine/document/entities/tests/rs_entity_pen_inheritance_tests.cpp)

    add_librecad_filter_micro_test(
        librecad_entity_container_replace_tests
        $<TARGET_OBJECTS:librecad_entity_replace_test_cases>)

    # Keep the mirror regression isolated from the full spline test runner in CI.
    add_librecad_filter_micro_test(
        librecad_spline_mirror_tests
        librecad/src/lib/engine/document/entities/tests/rs_spline_tests.cpp)
    target_sources(librecad_spline_mirror_tests PRIVATE
        librecad/src/lib/engine/document/entities/tests/lc_spline_fitpoints_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_spline_move_tests.cpp)

    # Exercise native offset invariants without building the full test suite.
    add_librecad_filter_micro_test(
        librecad_offset_native_tests
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurve_tests.cpp)
    target_sources(librecad_offset_native_tests PRIVATE
        librecad/src/lib/engine/document/entities/tests/lc_offsetcurvetransform_tests.cpp)

    add_librecad_filter_micro_test(
        librecad_dxf_closed_spline_tests
        librecad/src/lib/filters/tests/dxf_closed_spline_tests.cpp)
    target_sources(librecad_dxf_closed_spline_tests PRIVATE
        librecad/src/lib/filters/tests/lc_dxf_spline_points_dwg_tests.cpp
        librecad/src/lib/filters/tests/lc_dxf_fit_spline_tests.cpp)

    add_librecad_filter_micro_test(
        librecad_fit_source_characterization_tests
        librecad/src/lib/filters/tests/lc_offset_fit_source_characterization_tests.cpp)

    # Exercise the hatch geometry without building the complete test suite.
    add_librecad_filter_micro_test(
        librecad_hatch_tests
        librecad/src/lib/engine/document/entities/tests/rs_hatch_tests.cpp)
    target_sources(librecad_hatch_tests PRIVATE
        librecad/src/lib/filters/tests/lc_hatch_spline_precision_tests.cpp
        librecad/src/lib/filters/tests/lc_hatch_periodic_quadratic_tests.cpp
        librecad/src/lib/engine/document/container/tests/lc_loopclassifier_tests.cpp
        librecad/src/lib/engine/document/container/tests/lc_looputils_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_hatchdensity_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_hatchpattern_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_hyperbola_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_secondmoment_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_splinepoints_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_splinepoints_fit_tests.cpp
        librecad/src/lib/engine/document/entities/tests/lc_dimarrowtests.cpp
        librecad/src/lib/information/tests/lc_insidecontour_tests.cpp)

    # This standalone main interposes C++ allocation only in its own process.
    # Never link these overrides into a Catch2 or application executable.
    add_executable(librecad_entity_container_replace_failure_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/tests/rs_entitycontainer_replace_failure_tests.cpp)
    set_target_properties(librecad_entity_container_replace_failure_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(librecad_entity_container_replace_failure_tests PRIVATE
        ${SHARED_INCLUDES})
    target_link_libraries(librecad_entity_container_replace_failure_tests PRIVATE
        librecad_lib Qt6::Core Qt6::Gui Qt6::Network Qt6::PrintSupport Qt6::Svg Qt6::Widgets)
    target_compile_features(librecad_entity_container_replace_failure_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_entity_container_replace_failure_tests PRIVATE
        BUILD_TESTS=1 DWGSUPPORT _USE_MATH_DEFINES)
    if(MSVC)
        target_compile_options(librecad_entity_container_replace_failure_tests PRIVATE /bigobj)
    endif()

    # Standalone publication and offset ownership fault checks. Never link
    # these global-new overrides into librecad_tests, a Catch runner or the app.
    add_executable(librecad_offsetcurve_batch_failure_tests EXCLUDE_FROM_ALL
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_offsetcurve_batch_failure_tests.cpp)
    set_target_properties(librecad_offsetcurve_batch_failure_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(librecad_offsetcurve_batch_failure_tests PRIVATE ${SHARED_INCLUDES})
    target_link_libraries(librecad_offsetcurve_batch_failure_tests PRIVATE
        librecad_lib Qt6::Core Qt6::Gui Qt6::Network Qt6::PrintSupport Qt6::Svg Qt6::Widgets)
    target_compile_features(librecad_offsetcurve_batch_failure_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_offsetcurve_batch_failure_tests PRIVATE
        BUILD_TESTS=1 DWGSUPPORT _USE_MATH_DEFINES)
    if(MSVC)
        target_compile_options(librecad_offsetcurve_batch_failure_tests PRIVATE /bigobj)
    endif()

    # T readiness is an opt-in standalone process. No Catch/main-runner or
    # ordinary fast-lane registration may pull in its allocator interposition.
    # The registered kernel is supplied by librecad_lib, not compiled here.
    add_executable(librecad_offset_cache_trim_failure_tests EXCLUDE_FROM_ALL
        librecad/src/lib/modification/tests/lc_offsetcachetrim_failure_tests.cpp)
    set_target_properties(librecad_offset_cache_trim_failure_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(librecad_offset_cache_trim_failure_tests PRIVATE
        ${SHARED_INCLUDES})
    target_link_libraries(librecad_offset_cache_trim_failure_tests PRIVATE
        librecad_lib Qt6::Core Qt6::Gui Qt6::Network Qt6::PrintSupport Qt6::Svg Qt6::Widgets)
    target_compile_features(librecad_offset_cache_trim_failure_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_offset_cache_trim_failure_tests PRIVATE
        BUILD_TESTS=1 DWGSUPPORT _USE_MATH_DEFINES)
    if(MSVC)
        target_compile_options(librecad_offset_cache_trim_failure_tests PRIVATE /bigobj)
    endif()

    # Verify the public cache-check publication debit in an isolated process.
    # The global-new fault injector must never enter Catch or application runs.
    add_executable(librecad_offset_cache_check_failure_tests EXCLUDE_FROM_ALL
        librecad/src/lib/engine/document/entities/tests/lc_offset_cache_check_failure_tests.cpp)
    set_target_properties(librecad_offset_cache_check_failure_tests PROPERTIES
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(librecad_offset_cache_check_failure_tests PRIVATE ${SHARED_INCLUDES})
    target_link_libraries(librecad_offset_cache_check_failure_tests PRIVATE
        librecad_lib Qt6::Core Qt6::Gui Qt6::Network Qt6::PrintSupport Qt6::Svg Qt6::Widgets)
    target_compile_features(librecad_offset_cache_check_failure_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_offset_cache_check_failure_tests PRIVATE
        BUILD_TESTS=1 DWGSUPPORT _USE_MATH_DEFINES)
    if(MSVC)
        target_compile_options(librecad_offset_cache_check_failure_tests PRIVATE /bigobj)
    endif()

    # Keep the large corpus/diagnostic source isolated. It is an explicit
    # phase gate and should not lengthen the ordinary DWG fast lane.
    add_librecad_filter_micro_test(
        librecad_text_outline_tests
        librecad/src/lib/engine/document/entities/tests/lc_textoutline_tests.cpp)
    target_compile_definitions(librecad_text_outline_tests PRIVATE
        LC_OPENTYPE_TEST_FONT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/librecad/support/fonts/opentype/amiri-1.003/Amiri-Regular.ttf")
    target_link_libraries(librecad_text_outline_tests PRIVATE LibreCAD::OpenType)
    set(LIBRECAD_TEXT_NATIVE_TARGETS
        librecad_text_source_tests
        librecad_filter_writer_lifetime_tests
        librecad_entity_pen_inheritance_tests
        librecad_entity_container_replace_tests
        librecad_entity_container_replace_failure_tests
        librecad_text_outline_tests)
    add_custom_target(librecad_text_native_tests
        DEPENDS ${LIBRECAD_TEXT_NATIVE_TARGETS})
    if(LIBRECAD_REGISTER_INTEGRATION_TESTS)
        foreach(test_target IN LISTS LIBRECAD_TEXT_NATIVE_TARGETS)
            add_test(NAME ${test_target} COMMAND ${test_target})
            set_tests_properties(${test_target} PROPERTIES
                LABELS text-native
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        endforeach()
    endif()
    add_librecad_filter_micro_test(
        librecad_dwg_smoke_tests
        librecad/src/lib/filters/tests/dwg_smoke_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_acis_wireframe_tests
        librecad/src/lib/filters/tests/acis_wireframe_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_draw_fast_tests
        librecad/src/lib/creation/tests/lc_action_draw_fast_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_snapper_tests
        librecad/src/lib/actions/tests/lc_snappercatchtests.cpp)
    add_librecad_filter_micro_test(
        librecad_snake_action_tests
        librecad/src/lib/creation/tests/lc_action_draw_line_snake_tests.cpp)
    target_include_directories(librecad_snake_action_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include")
    target_include_directories(librecad_draw_fast_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include")
    add_librecad_filter_micro_test(
        librecad_polyline_command_tests
        librecad/src/lib/creation/tests/lc_action_draw_polyline_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_spline_command_tests
        librecad/src/lib/creation/tests/lc_action_draw_spline_tests.cpp)
    target_compile_definitions(librecad_spline_command_tests PRIVATE
        LIBRECAD_TEST_TRANSLATION_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(librecad_spline_command_tests librecad_test_translations)
    add_librecad_filter_micro_test(
        librecad_draft_lines_tests
        librecad/src/ui/view/tests/qg_graphicview_draft_lines_tests.cpp)
    # Isolate GUI tests from the text tests' static offscreen bootstraps.
    add_librecad_filter_micro_test(
        librecad_painter_tests
        librecad/src/lib/gui/tests/rs_painter_tests.cpp)
    target_sources(librecad_painter_tests PRIVATE
        librecad/src/lib/gui/tests/lc_graphicviewrenderer_tests.cpp
        librecad/src/lib/gui/tests/lc_linetype_render_tests.cpp
        librecad/src/lib/gui/tests/lc_selected_insert_tests.cpp)
    add_librecad_filter_micro_test(
        librecad_dock_layout_tests
        librecad/src/ui/main/tests/lc_docklayout_tests.cpp)
    target_sources(librecad_dock_layout_tests PRIVATE $<TARGET_OBJECTS:librecad_micro_test_resources>)
    # The shortcut test loads the built Chinese catalogs, as in librecad_tests.
    target_compile_definitions(librecad_dock_layout_tests PRIVATE
        LIBRECAD_TEST_TRANSLATION_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    # The staged import tests launch the real worker beside the test binary.
    add_dependencies(librecad_dock_layout_tests librecad_test_translations librecad_offset_test_helper)
    # lc_docklayout_tests.cpp includes qg_activelayername.h, which includes its uic output.
    target_include_directories(librecad_dock_layout_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include")
    add_librecad_filter_micro_test(
        librecad_linetype_ui_tests
        librecad/src/ui/components/comboboxes/tests/qg_linetypebox_tests.cpp)
    target_sources(librecad_linetype_ui_tests PRIVATE
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_property_linetype_tests.cpp
        librecad/src/ui/components/pen/tests/qg_widgetpen_tests.cpp
        librecad/src/ui/components/toolbars/tests/qg_pentoolbar_tests.cpp
        librecad/src/ui/dialogs/entity/tests/lc_entity_dialog_linetype_tests.cpp
        librecad/src/ui/dialogs/tests/lc_layer_dialog_linetype_tests.cpp
        librecad/src/ui/dialogs/actions/quick_selection/tests/lc_quickselection_linetype_tests.cpp
        librecad/src/ui/dock_widgets/pen_palette/tests/lc_penpalette_linetype_tests.cpp
        librecad/src/ui/dialogs/settings/dimstyles/dimstyle_manager/tests/lc_dlgdimstylemanager_linetype_tests.cpp
        librecad/src/ui/dialogs/settings/options_drawing/tests/lc_dlgloadlinetypes_tests.cpp
        librecad/src/ui/dialogs/settings/options_drawing/tests/lc_dlglinetypeeditor_tests.cpp
        librecad/src/ui/dialogs/settings/options_drawing/tests/lc_dlgexportlinetypes_tests.cpp
        librecad/src/ui/dialogs/settings/options_drawing/tests/lc_linetypestab_tests.cpp
        $<TARGET_OBJECTS:librecad_micro_test_resources>)
    # Later rungs test widgets whose headers include their uic output.
    target_include_directories(librecad_linetype_ui_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include")
    add_librecad_filter_micro_test(
        librecad_layer_ui_tests
        librecad/src/ui/dock_widgets/layer_widget/tests/lc_activelayerdocks_tests.cpp)
    # Share the Qt resources with the block-save and file-dialog tests.
    target_sources(librecad_layer_ui_tests PRIVATE $<TARGET_OBJECTS:librecad_micro_test_resources>
        librecad/src/lib/engine/document/layers/tests/lc_layernames_tests.cpp
        librecad/src/ui/dialogs/tests/lc_filedialog_tests.cpp
        librecad/src/ui/dock_widgets/views_list/tests/lc_namedviewsmodel_tests.cpp)
    target_include_directories(librecad_layer_ui_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include")
    add_librecad_filter_micro_test(
        librecad_colorbox_ui_tests
        librecad/src/ui/components/comboboxes/tests/lc_colorbox_tests.cpp)
    target_sources(librecad_colorbox_ui_tests PRIVATE $<TARGET_OBJECTS:librecad_micro_test_resources>)
    add_librecad_filter_micro_test(
        librecad_dimension_clipboard_tests
        librecad/src/lib/engine/document/entities/tests/lc_dimension_clipboard_tests.cpp)
    target_sources(librecad_dimension_clipboard_tests PRIVATE
        librecad/src/lib/engine/document/entities/tests/lc_dimarc_tests.cpp
        librecad/src/ui/dock_widgets/property_sheet/tests/lc_property_copy_tests.cpp
        librecad/src/ui/main/tests/lc_docklayout_tests.cpp
        $<TARGET_OBJECTS:librecad_micro_test_resources>)
    target_compile_definitions(librecad_dimension_clipboard_tests PRIVATE
        LIBRECAD_TEST_TRANSLATION_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(librecad_dimension_clipboard_tests librecad_test_translations)
    # it compiles lc_docklayout_tests.cpp too (see librecad_dock_layout_tests)
    target_include_directories(librecad_dimension_clipboard_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include")
    add_librecad_filter_micro_test(
        librecad_printing_tests
        librecad/src/lib/printing/tests/lc_printingtests.cpp)
    add_librecad_filter_micro_test(
        librecad_translation_fallback_tests
        librecad/src/lib/engine/tests/rs_system_translation_tests.cpp)
    # The Welcome dialog normally belongs to the application executable.
    set_target_properties(librecad_translation_fallback_tests PROPERTIES AUTOMOC ON AUTOUIC ON)
    target_sources(librecad_translation_fallback_tests PRIVATE
        librecad/src/ui/dialogs/main/qg_dlginitial.cpp
        librecad/src/ui/dialogs/main/qg_dlginitial.h
        librecad/src/ui/dialogs/main/qg_dlginitial.ui
        librecad/src/ui/dialogs/tests/lc_language_selection_tests.cpp
        librecad/src/ui/main/tests/lc_layouttabbar_translation_tests.cpp
        librecad/src/ui/components/comboboxes/tests/qg_widthbox_translation_tests.cpp
        librecad/src/ui/dialogs/tests/lc_translation_catalog_tests.cpp
        librecad/src/ui/dialogs/file/export/image/tests/qg_imageoptions_translation_tests.cpp)
    target_include_directories(librecad_translation_fallback_tests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/librecad_lib_autogen/include")
    target_compile_definitions(librecad_translation_fallback_tests PRIVATE
        LIBRECAD_TEST_TRANSLATION_DIR="${CMAKE_CURRENT_BINARY_DIR}"
        LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_dependencies(librecad_translation_fallback_tests librecad_test_translations)
    add_executable(librecad_console_command_utils_tests
        EXCLUDE_FROM_ALL
        ${LIBRECAD_TEST_SETTINGS_ISOLATION_SOURCE}
        ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE}
        librecad/src/main/console_command_utils.cpp
        librecad/src/main/tests/console_command_utils_tests.cpp
    )
    set_target_properties(librecad_console_command_utils_tests PROPERTIES
        AUTOMOC OFF
        AUTOUIC OFF
        AUTORCC OFF
    )
    target_include_directories(librecad_console_command_utils_tests PRIVATE
        ${SHARED_INCLUDES})
    target_link_libraries(librecad_console_command_utils_tests PRIVATE
                           librecad_lib
                           Catch2::Catch2WithMain
                           Qt6::Core
                           Qt6::Gui
                           Qt6::Network
                           Qt6::PrintSupport
                           Qt6::Svg
                           Qt6::Widgets
    )
    target_compile_features(librecad_console_command_utils_tests PRIVATE cxx_std_17)
    target_compile_definitions(librecad_console_command_utils_tests PRIVATE
        BUILD_TESTS=1
        DWGSUPPORT
        _USE_MATH_DEFINES
        LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata"
    )

    foreach(test_source IN LISTS LIBRECAD_FAST_TEST_SOURCES)
        get_filename_component(test_stem "${test_source}" NAME_WE)
        add_librecad_filter_micro_test("librecad_${test_stem}" "${test_source}")
    endforeach()
    # slotFileExport is defined in console_dxf2png.cpp and the LC_Console
    # helpers in console_command_utils.cpp (application sources, no main()),
    # so the SVG export test compiles both translation units directly.
    target_sources(librecad_lc_consolesvgexporttests PRIVATE
        librecad/src/main/console_command_utils.cpp
        librecad/src/main/console_dxf2png.cpp)
    target_sources(librecad_console_command_utils_tests PRIVATE
        librecad/src/main/main.cpp
        librecad/src/main/tests/lc_consoleimporttests.cpp)
    add_dependencies(librecad_console_command_utils_tests librecad_offset_test_helper)

    # A parser-only lane for the tight implementation loop.  The existing
    # librecad_*_fast_tests targets intentionally exercise the LibreCAD filter,
    # but that also pulls the 240 MiB application library into every link.
    # Keep pure libdxfrw tests on a small independent archive so a DWG/DXF
    # wire-format edit does not rebuild or relink unrelated application code.
    set(LIBDXFRW_FAST_DWG_TEST_SOURCES
        librecad/src/lib/filters/tests/dwg_buffer_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_decompress18_tests.cpp
        librecad/src/lib/filters/tests/dwg_entity_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/lc_attrib_embedded_mtext_dwg_tests.cpp
        librecad/src/lib/filters/tests/dwg_header_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_handseed_tests.cpp
        librecad/src/lib/filters/tests/dynblock_tests.cpp
        librecad/src/lib/filters/tests/dwg_object_encode_round_trip_tests.cpp
        librecad/src/lib/filters/tests/dwg_object_frame_tests.cpp
        librecad/src/lib/filters/tests/dwg_safety_tests.cpp
        librecad/src/lib/filters/tests/mesh_tests.cpp
    )
    # These translation units are intentionally excluded from the default
    # parser lane: their cases require real DWG fixtures or external data.
    # Keep them available as an explicit checkpoint without paying their
    # compile cost for every ordinary DWG edit.
    set(LIBDXFRW_SLOW_DWG_TEST_SOURCES
        librecad/src/lib/filters/tests/evalgraph_tests.cpp
        librecad/src/lib/filters/tests/acsh_tests.cpp
        librecad/src/lib/filters/tests/acsh_shapes_tests.cpp
    )
    set(LIBDXFRW_FAST_DXF_TEST_SOURCES
        librecad/src/lib/filters/tests/dxf_attribute_tests.cpp
        librecad/src/lib/filters/tests/dxf_object_tests.cpp
        librecad/src/lib/filters/tests/field_dxf_tests.cpp
        librecad/src/lib/filters/tests/mleader_dxf_context_tests.cpp
        librecad/src/lib/filters/tests/mesh_tests.cpp
    )
    set(LIBDXFRW_FAST_TEST_SOURCES
        ${LIBDXFRW_FAST_DWG_TEST_SOURCES}
        ${LIBDXFRW_FAST_DXF_TEST_SOURCES}
    )
    list(REMOVE_DUPLICATES LIBDXFRW_FAST_TEST_SOURCES)

    add_library(libdxfrw_test_core STATIC EXCLUDE_FROM_ALL ${LIBDXFRW_SOURCES})
    set_target_properties(libdxfrw_test_core PROPERTIES
        AUTOMOC OFF
        AUTOUIC OFF
        AUTORCC OFF
    )
    target_compile_features(libdxfrw_test_core PUBLIC cxx_std_17)
    if (MSVC)
        target_compile_options(libdxfrw_test_core PRIVATE /bigobj)
    endif ()
    target_compile_definitions(libdxfrw_test_core PRIVATE
        DWGSUPPORT
        _USE_MATH_DEFINES
    )
    target_include_directories(libdxfrw_test_core PRIVATE ${SHARED_INCLUDES})

    # The HANDSEED writer regression needs only the common parser helpers, not
    # version-specific DWG readers, the public facade, or the application.
    # Keep that smaller writer-focused archive for its L1 loop.
    set(LIBDXFRW_DWG_WRITER_TEST_CORE_SOURCES
        libraries/libdxfrw/src/intern/drw_dbg.cpp
        libraries/libdxfrw/src/intern/drw_textcodec.cpp
        libraries/libdxfrw/src/intern/dwgbuffer.cpp
        libraries/libdxfrw/src/intern/dwgobjectframe.cpp
        libraries/libdxfrw/src/intern/dwgbufferw.cpp
        libraries/libdxfrw/src/intern/dwgwriter15.cpp
        libraries/libdxfrw/src/intern/dwgwriter18.cpp
        libraries/libdxfrw/src/intern/dwgwriter21.cpp
        libraries/libdxfrw/src/intern/dwg_dxf_output_transaction.cpp
        libraries/libdxfrw/src/intern/dwgwriterlayoutvalidation.cpp
        libraries/libdxfrw/src/intern/dwgwriter24.cpp
        libraries/libdxfrw/src/intern/dwgwriter27.cpp
        libraries/libdxfrw/src/intern/dwgwriter32.cpp
        libraries/libdxfrw/src/intern/dwgreader.cpp
        libraries/libdxfrw/src/intern/proxygraphicdecoder.cpp
        libraries/libdxfrw/src/intern/dwgutil.cpp
        libraries/libdxfrw/src/intern/dxfreader.cpp
        libraries/libdxfrw/src/intern/dxfwriter.cpp
        libraries/libdxfrw/src/intern/rscodec.cpp
        libraries/libdxfrw/src/drw_acis.cpp
        libraries/libdxfrw/src/drw_base.cpp
        libraries/libdxfrw/src/drw_classes.cpp
        libraries/libdxfrw/src/drw_datastorage.cpp
        libraries/libdxfrw/src/drw_entities.cpp
        libraries/libdxfrw/src/drw_header.cpp
        libraries/libdxfrw/src/drw_objects.cpp
    )
    add_library(libdxfrw_dwg_writer_test_core STATIC EXCLUDE_FROM_ALL
                ${LIBDXFRW_DWG_WRITER_TEST_CORE_SOURCES})
    set_target_properties(libdxfrw_dwg_writer_test_core PROPERTIES
        AUTOMOC OFF
        AUTOUIC OFF
        AUTORCC OFF
    )
    target_compile_features(libdxfrw_dwg_writer_test_core PUBLIC cxx_std_17)
    if (MSVC)
        target_compile_options(libdxfrw_dwg_writer_test_core PRIVATE /bigobj)
    endif ()
    target_compile_definitions(libdxfrw_dwg_writer_test_core PRIVATE
        DWGSUPPORT
        DWG_LAYOUT_VALIDATION_TESTS
        _USE_MATH_DEFINES
    )
    target_include_directories(libdxfrw_dwg_writer_test_core PRIVATE ${SHARED_INCLUDES})

    function(add_libdxfrw_fast_test target)
        add_executable(${target} EXCLUDE_FROM_ALL
            ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE} ${ARGN})
        set_target_properties(${target} PROPERTIES
            AUTOMOC OFF
            AUTOUIC OFF
            AUTORCC OFF
        )
        target_include_directories(${target} PRIVATE ${SHARED_INCLUDES})
        target_link_libraries(${target} PRIVATE
                               libdxfrw_test_core
                               Catch2::Catch2WithMain)
        target_compile_features(${target} PRIVATE cxx_std_17)
        if (MSVC)
            target_compile_options(${target} PRIVATE /bigobj)
        endif ()
        target_compile_definitions(${target} PRIVATE
            BUILD_TESTS=1
            DWGSUPPORT
            _USE_MATH_DEFINES
            LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
            LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata"
        )
    endfunction()

    add_libdxfrw_fast_test(libdxfrw_fast_tests
                           ${LIBDXFRW_FAST_TEST_SOURCES})
    add_libdxfrw_fast_test(libdxfrw_dwg_fast_tests
                           ${LIBDXFRW_FAST_DWG_TEST_SOURCES})
    add_libdxfrw_fast_test(libdxfrw_dxf_fast_tests
                           ${LIBDXFRW_FAST_DXF_TEST_SOURCES})
    # Canonical embedded-object framing must work without the application.
    add_libdxfrw_fast_test(libdxfrw_dxf_embedded_scope_tests
        librecad/src/lib/filters/tests/dxf_embeddedtext_scope_tests.cpp)
    target_link_libraries(libdxfrw_dxf_embedded_scope_tests PRIVATE Qt6::Core)
    if(NOT MSVC)
        target_compile_options(libdxfrw_dxf_embedded_scope_tests PRIVATE
            -Wall -Wextra -Werror -pedantic)
    endif()
    # Explicit per-call verified writes are independent of model/carrier code.
    add_libdxfrw_fast_test(libdxfrw_verified_write_tests
        librecad/src/lib/filters/tests/dwg_dxf_verified_write_tests.cpp)
    target_include_directories(libdxfrw_verified_write_tests PRIVATE
        libraries/libdxfrw/tests/fuzz)
    target_compile_definitions(libdxfrw_verified_write_tests PRIVATE
        LC_VERIFIED_STAGE_TEST_ROOT="${CMAKE_CURRENT_BINARY_DIR}")
    if(NOT MSVC)
        target_compile_options(libdxfrw_verified_write_tests PRIVATE
            -Wall -Wextra -Werror -pedantic)
    endif()
    if(LIBRECAD_REGISTER_INTEGRATION_TESTS OR LIBRECAD_REGISTER_FORMAT_TESTS OR LIBRECAD_REGISTER_FULL_TESTS)
        add_test(NAME libdxfrw_dxf_embedded_scope_tests
            COMMAND libdxfrw_dxf_embedded_scope_tests)
        add_test(NAME libdxfrw_verified_write_tests
            COMMAND libdxfrw_verified_write_tests)
    endif()
    add_libdxfrw_fast_test(libdxfrw_slow_tests
                           ${LIBDXFRW_SLOW_DWG_TEST_SOURCES})

    add_executable(libdxfrw_dwg_handseed_tests EXCLUDE_FROM_ALL
        ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE}
        librecad/src/lib/filters/tests/dwg_handseed_tests.cpp)
    set_target_properties(libdxfrw_dwg_handseed_tests PROPERTIES
        AUTOMOC OFF
        AUTOUIC OFF
        AUTORCC OFF
    )
    target_include_directories(libdxfrw_dwg_handseed_tests PRIVATE ${SHARED_INCLUDES})
    target_link_libraries(libdxfrw_dwg_handseed_tests PRIVATE
        libdxfrw_dwg_writer_test_core
        Catch2::Catch2WithMain)
    target_compile_features(libdxfrw_dwg_handseed_tests PRIVATE cxx_std_17)
    target_compile_definitions(libdxfrw_dwg_handseed_tests PRIVATE
        BUILD_TESTS=1
        DWGSUPPORT
        _USE_MATH_DEFINES
        LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata"
    )

    add_executable(libdxfrw_dwg_layout_validation_tests EXCLUDE_FROM_ALL
        ${LIBRECAD_TEST_TEMP_DIRECTORY_SOURCE}
        librecad/src/lib/filters/tests/dwg_layout_validation_tests.cpp)
    set_target_properties(libdxfrw_dwg_layout_validation_tests PROPERTIES
        AUTOMOC OFF
        AUTOUIC OFF
        AUTORCC OFF
    )
    target_include_directories(libdxfrw_dwg_layout_validation_tests PRIVATE
        ${SHARED_INCLUDES})
    target_link_libraries(libdxfrw_dwg_layout_validation_tests PRIVATE
        libdxfrw_dwg_writer_test_core
        Catch2::Catch2WithMain)
    target_compile_features(libdxfrw_dwg_layout_validation_tests PRIVATE cxx_std_17)
    target_compile_definitions(libdxfrw_dwg_layout_validation_tests PRIVATE
        BUILD_TESTS=1
        DWGSUPPORT
        DWG_LAYOUT_VALIDATION_TESTS
        _USE_MATH_DEFINES
        LIBRECAD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        LIBRECAD_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/testdata"
    )

    # Give each parser regression source its own opt-in executable. The
    # grouped format targets are useful for family checkpoints, but compiling
    # every test translation unit is unnecessary when one regression is being
    # edited. These targets share libdxfrw_test_core and are not registered
    # with CTest.
    foreach(test_source IN LISTS LIBDXFRW_FAST_TEST_SOURCES)
        get_filename_component(test_stem "${test_source}" NAME_WE)
        if(test_stem STREQUAL "dwg_handseed_tests")
            continue()
        endif()
        add_libdxfrw_fast_test("libdxfrw_${test_stem}" "${test_source}")
    endforeach()
    foreach(test_source IN LISTS LIBDXFRW_SLOW_DWG_TEST_SOURCES)
        get_filename_component(test_stem "${test_source}" NAME_WE)
        add_libdxfrw_fast_test("libdxfrw_${test_stem}" "${test_source}")
    endforeach()

    # Keep the complete application test executable out of ordinary CTest.
    # It remains an explicit target and can be registered for a release gate.
    if (LIBRECAD_REGISTER_FULL_TESTS)
        add_test(NAME librecad_tests
            COMMAND $<TARGET_FILE:librecad_tests>
                ${LIBRECAD_FAST_TEST_EXCLUDES}
                --reporter compact)
        set_tests_properties(librecad_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LIBRECAD_TEST_OFFSET_WORKER_TIMEOUT_MS=30000"
        )
        # A relative configfile: Qt splits the platform argument at colons, as in C:/
        add_test(NAME librecad_dock_layout_tests
            COMMAND $<TARGET_FILE:librecad_dock_layout_tests> "[dock-window]" --reporter compact)
        set_tests_properties(librecad_dock_layout_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen:configfile=librecad/src/ui/main/tests/lc_docklayout_screen.json"
            TIMEOUT 120)
    endif()
    if (LIBRECAD_REGISTER_INTEGRATION_TESTS)
        add_test(NAME librecad_offset_external_plugin_tests
            COMMAND $<TARGET_FILE:librecad_offset_external_plugin_tests>
                "[plugins][offsetcurve][block-import][external]" --reporter compact)
        set_tests_properties(librecad_offset_external_plugin_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            TIMEOUT 120)
        add_test(NAME librecad_console_import_tests
            COMMAND $<TARGET_FILE:librecad_console_command_utils_tests>
                "[console][import],[console][startup]" --reporter compact)
        set_tests_properties(librecad_console_import_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_offset_import_identity_tests
            COMMAND $<TARGET_FILE:librecad_offset_hostilefile_tests>
                "[lc-offsetcurve][import-session][snapshot][identity]" --reporter compact)
        set_tests_properties(librecad_offset_import_identity_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_offset_area_preparation_tests
            COMMAND $<TARGET_FILE:librecad_offset_source_preparation_tests>
                "[modification][offset][area]" --reporter compact)
        set_tests_properties(librecad_offset_area_preparation_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_offset_ordered_preparation_tests
            COMMAND $<TARGET_FILE:librecad_offset_source_preparation_tests>
                "[modification][offset][ordered-preparation]" --reporter compact)
        set_tests_properties(librecad_offset_ordered_preparation_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_library_browser_layout_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[library-browser]" --reporter compact)
        set_tests_properties(librecad_library_browser_layout_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_translation_fallback_tests
            COMMAND $<TARGET_FILE:librecad_translation_fallback_tests> --reporter compact)
        set_tests_properties(librecad_translation_fallback_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_hatch_tests
            COMMAND $<TARGET_FILE:librecad_hatch_tests>
                ${LIBRECAD_FAST_TEST_EXCLUDES} --reporter compact)
        set_tests_properties(librecad_hatch_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS hatch TIMEOUT 300)
        add_test(NAME librecad_spline_mirror_tests
            COMMAND $<TARGET_FILE:librecad_spline_mirror_tests>
                "[RS_Spline][mirror][wrapped]" --reporter compact)
        set_tests_properties(librecad_spline_mirror_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-mirror TIMEOUT 120)
        add_test(NAME librecad_spline_small_gap_tests
            COMMAND $<TARGET_FILE:librecad_spline_mirror_tests>
                "[stroke-small-gap]" --reporter compact --warn NoAssertions)
        add_test(NAME librecad_spline_r12_small_gap_tests
            COMMAND $<TARGET_FILE:librecad_dxf_closed_spline_tests>
                "[stroke-small-gap]" --reporter compact --warn NoAssertions)
        add_test(NAME librecad_spline_explode_component_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[spline][explode][components],[lc-offsetcurve][f-actions][explode]"
                --reporter compact --warn NoAssertions)
        set_tests_properties(librecad_spline_small_gap_tests
            librecad_spline_r12_small_gap_tests librecad_spline_explode_component_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-components TIMEOUT 120)
        add_test(NAME librecad_spline_wrapped_weights_tests
            COMMAND $<TARGET_FILE:librecad_spline_mirror_tests>
                "[RS_Spline][wrapped][malformed-weights]" --reporter compact)
        set_tests_properties(librecad_spline_wrapped_weights_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-wrapped TIMEOUT 120)
        add_test(NAME librecad_spline_scale_tolerance_tests
            COMMAND $<TARGET_FILE:librecad_spline_mirror_tests>
                "[RS_Spline][fitpoints][scale-tolerance]" --reporter compact)
        set_tests_properties(librecad_spline_scale_tolerance_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-tolerance TIMEOUT 120)
        add_test(NAME librecad_spline_transform_freshness_tests
            COMMAND $<TARGET_FILE:librecad_spline_mirror_tests>
                "[RS_Spline][fitpoints][transform-freshness]" --reporter compact)
        set_tests_properties(librecad_spline_transform_freshness_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-freshness TIMEOUT 120)
        add_test(NAME librecad_spline_scale_modification_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[modification][spline][scale-tolerance]" --reporter compact)
        add_test(NAME librecad_spline_scale_action_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[lc-offsetcurve][f-actions][scale][refusal]" --reporter compact)
        add_test(NAME librecad_insert_scale_refusal_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[modification][insert][spline][scale-refusal]" --reporter compact)
        add_test(NAME librecad_insert_expansion_refusal_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[insert-transform][spline][scale-refusal]" --reporter compact)
        add_test(NAME librecad_insert_retired_document_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[entity-container][replace][retired-document]" --reporter compact)
        set_tests_properties(librecad_spline_scale_modification_tests librecad_spline_scale_action_tests librecad_insert_scale_refusal_tests librecad_insert_expansion_refusal_tests librecad_insert_retired_document_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-scale-action TIMEOUT 120)
        add_test(NAME librecad_spline_scale_paste_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[copy][paste][spline][scale-refusal]" --reporter compact)
        add_test(NAME librecad_insert_copy_staging_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[copy][insert][staging]" --reporter compact)
        set_tests_properties(librecad_spline_scale_paste_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-scale-action TIMEOUT 120)
        set_tests_properties(librecad_insert_copy_staging_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-scale-action TIMEOUT 120)
        add_test(NAME librecad_spline_paste_action_refusal_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[paste-action][spline][scale-refusal]" --reporter compact)
        set_tests_properties(librecad_spline_paste_action_refusal_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-scale-action TIMEOUT 120)
        add_test(NAME librecad_offset_native_tests
            COMMAND $<TARGET_FILE:librecad_offset_native_tests>
                "[lc-offsetcurve][native]" --reporter compact)
        set_tests_properties(librecad_offset_native_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS offset-native TIMEOUT 180)
        add_test(NAME librecad_property_storage_lifetime_tests
            COMMAND $<TARGET_FILE:librecad_offset_properties_sheet_tests>
                "[property-storage]" --reporter compact)
        set_tests_properties(librecad_property_storage_lifetime_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS offset-native TIMEOUT 120)
        add_test(NAME librecad_offset_properties_linetype_tests
            COMMAND $<TARGET_FILE:librecad_offset_properties_sheet_tests>
                "[gui][properties][offsetcurve][linetype]" --reporter compact)
        set_tests_properties(librecad_offset_properties_linetype_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS offset-native TIMEOUT 120)
        add_test(NAME librecad_spline_current_net_tangent_tests
            COMMAND $<TARGET_FILE:librecad_spline_mirror_tests>
                "[RS_Spline][fitpoints][tangents][stale-display]" --reporter compact)
        set_tests_properties(librecad_spline_current_net_tangent_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-budget TIMEOUT 120)
        add_test(NAME librecad_spline_curve_certificate_tests
            COMMAND $<TARGET_FILE:librecad_spline_mirror_tests>
                "[RS_Spline][fitpoints][tangents][certificate],[RS_Spline][bounds][weight-products],[RS_Spline][bounds][cached-display],[RS_Spline][fitpoints][shear-tolerance],[RS_Spline][fitpoints][rotation-tolerance],[RS_Spline][move][staging]" --reporter compact)
        set_tests_properties(librecad_spline_curve_certificate_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-budget TIMEOUT 120)
        add_test(NAME librecad_insert_cache_staging_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[copy][insert][staging],[copy][paste][spline][move-refusal]" --reporter compact)
        set_tests_properties(librecad_insert_cache_staging_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS insert-copy TIMEOUT 120)
        add_test(NAME librecad_dimension_arrow_clone_tests
            COMMAND $<TARGET_FILE:librecad_hatch_tests>
                "[dimension][arrow][clone][cached-display]" --reporter compact)
        set_tests_properties(librecad_dimension_arrow_clone_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS dimension-copy TIMEOUT 120)
        add_test(NAME librecad_splinepoints_fit_verifier_tests
            COMMAND $<TARGET_FILE:librecad_hatch_tests>
                "[LC_SplinePoints][fit-tangents][tiny-direction],[LC_SplinePoints][fit-tangents][nearest-parameter],[LC_SplinePoints][fit-tangents][certificate]~[.slow]" --reporter compact)
        set_tests_properties(librecad_splinepoints_fit_verifier_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-budget TIMEOUT 120)
        add_test(NAME librecad_splinepoints_high_origin_tests
            COMMAND $<TARGET_FILE:librecad_hatch_tests>
                "[LC_SplinePoints][nearest-parameter][high-origin],[LC_SplinePoints][length][xyz],[LC_SplinePoints][intersection][scaled],[LC_SplinePoints][intersection][conic-line]" --reporter compact)
        set_tests_properties(librecad_splinepoints_high_origin_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-budget TIMEOUT 120)
        add_test(NAME librecad_offset_fit_binding_snapshot_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_publication_tests>
                "[lc-offsetcurve][creation-sources][fit-seal],[lc-offsetcurve][creation-sources][fit-binding]" --reporter compact)
        set_tests_properties(librecad_offset_fit_binding_snapshot_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS offset-native TIMEOUT 120)
        add_test(NAME librecad_offset_fit_binding_worker_tests
            COMMAND $<TARGET_FILE:librecad_offset_worker_client_tests>
                "[lc-offsetcurve][worker-client][spline][mixed-fit][fit-binding][characterization]" --reporter compact)
        set_tests_properties(librecad_offset_fit_binding_worker_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS offset-native TIMEOUT 120)
        add_test(NAME librecad_offset_transform_staging_tests
            COMMAND $<TARGET_FILE:librecad_offset_native_tests>
                "[lc-offsetcurve][transform-tool]" --reporter compact)
        set_tests_properties(librecad_offset_transform_staging_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS offset-native TIMEOUT 120)
        add_test(NAME librecad_quadratic_fit_tangent_budget_tests
            COMMAND $<TARGET_FILE:librecad_offset_native_tests>
                "[curve-offset][fit-tangent-budget]" --reporter compact)
        set_tests_properties(librecad_quadratic_fit_tangent_budget_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-budget TIMEOUT 120)
        add_test(NAME librecad_quadratic_fit_tangent_worker_tests
            COMMAND $<TARGET_FILE:librecad_offset_worker_kernel_tests>
                "[lc-offsetcurve][worker-kernel][fit-tangent-budget]" --reporter compact)
        add_test(NAME librecad_quadratic_fit_tangent_document_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[modification][offsetcurve][fit-tangent-budget]" --reporter compact)
        add_test(NAME librecad_offset_preview_source_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[curve-offset][action][preview]" --warn NoAssertions --reporter compact)
        set_tests_properties(librecad_offset_preview_source_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS offset-native TIMEOUT 120)
        add_test(NAME librecad_quadratic_fit_tangent_view_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[curve-offset][action][fit-tangent-budget]" --reporter compact)
        set_tests_properties(librecad_quadratic_fit_tangent_worker_tests librecad_quadratic_fit_tangent_document_tests librecad_quadratic_fit_tangent_view_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-budget TIMEOUT 120)
        add_test(NAME librecad_insert_block_source_copy_tests
            COMMAND $<TARGET_FILE:librecad_offset_creation_action_tests>
                "[copy][insert][block-source]" --reporter compact)
        set_tests_properties(librecad_insert_block_source_copy_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-scale-action TIMEOUT 120)
        add_test(NAME librecad_spline_fit_tangent_budget_tests
            COMMAND $<TARGET_FILE:librecad_spline_mirror_tests>
                "[RS_Spline][fitpoints][tangents][budget]" --reporter compact)
        set_tests_properties(librecad_spline_fit_tangent_budget_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-budget TIMEOUT 120)
        add_test(NAME librecad_dxf_closed_spline_budget_tests
            COMMAND $<TARGET_FILE:librecad_dxf_closed_spline_tests>
                "[dxf][filter][spline][fit-points][budget]" --reporter compact)
        set_tests_properties(librecad_dxf_closed_spline_budget_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-budget TIMEOUT 180)
        add_test(NAME librecad_fit_source_characterization_tests
            COMMAND $<TARGET_FILE:librecad_fit_source_characterization_tests>
                "[dxf][filter][spline][fit-points][mixed-control-fit][characterization]"
                --reporter compact)
        set_tests_properties(librecad_fit_source_characterization_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS spline-fit-source TIMEOUT 120)
        add_test(NAME librecad_dimension_clipboard_tests
            COMMAND $<TARGET_FILE:librecad_dimension_clipboard_tests> "[clipboard],[dimension]" --reporter compact)
        set_tests_properties(librecad_dimension_clipboard_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            LABELS dimension-clipboard TIMEOUT 120)
        add_test(NAME librecad_painter_tests
            COMMAND $<TARGET_FILE:librecad_painter_tests> --reporter compact)
        set_tests_properties(librecad_painter_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_linetype_ui_tests
            COMMAND $<TARGET_FILE:librecad_linetype_ui_tests> --reporter compact)
        set_tests_properties(librecad_linetype_ui_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_layer_ui_tests
            COMMAND $<TARGET_FILE:librecad_layer_ui_tests> --reporter compact)
        set_tests_properties(librecad_layer_ui_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_colorbox_ui_tests
            COMMAND $<TARGET_FILE:librecad_colorbox_ui_tests> --reporter compact)
        set_tests_properties(librecad_colorbox_ui_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_console_svg_tests
            COMMAND $<TARGET_FILE:librecad_lc_consolesvgexporttests>
                "[console]" --reporter compact)
        set_tests_properties(librecad_console_svg_tests PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        add_test(NAME librecad_dwg_fast_tests
            COMMAND $<TARGET_FILE:librecad_dwg_fast_tests>
                ${LIBRECAD_FAST_TEST_EXCLUDES}
                --reporter compact)
        set_tests_properties(librecad_dwg_fast_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        )
        # The Linux bounded-format workflow builds this writer target.  The
        # Windows integration lane does not, so keep its CTest set unchanged.
        if (NOT WIN32)
            add_test(NAME librecad_dwg_ellipse_interop
                COMMAND $<TARGET_FILE:librecad_dwg_write_fast_tests>
                    "[dwg-write][ellipse][interop]" --warn NoAssertions --reporter compact)
            set_tests_properties(librecad_dwg_ellipse_interop PROPERTIES
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
        endif()
        add_test(NAME librecad_dxf_fast_tests
            COMMAND $<TARGET_FILE:librecad_dxf_fast_tests>
                ${LIBRECAD_FAST_TEST_EXCLUDES}
                --reporter compact)
        set_tests_properties(librecad_dxf_fast_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        )
    endif()
    if (LIBRECAD_REGISTER_FORMAT_TESTS)
        add_test(NAME libdxfrw_dwg_layout_validation_tests
            COMMAND $<TARGET_FILE:libdxfrw_dwg_layout_validation_tests>
                --reporter compact)
        set_tests_properties(libdxfrw_dwg_layout_validation_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        )
        add_test(NAME libdxfrw_dwg_fast_tests
            COMMAND $<TARGET_FILE:libdxfrw_dwg_fast_tests>
                ${LIBRECAD_FAST_TEST_EXCLUDES}
                --reporter compact)
        set_tests_properties(libdxfrw_dwg_fast_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        )
        add_test(NAME libdxfrw_dxf_fast_tests
            COMMAND $<TARGET_FILE:libdxfrw_dxf_fast_tests>
                ${LIBRECAD_FAST_TEST_EXCLUDES}
                --reporter compact)
        set_tests_properties(libdxfrw_dxf_fast_tests PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        )
    endif()
    if (LIBRECAD_REGISTER_FULL_TESTS)
        add_test(NAME phase_c_required_tags
            COMMAND ${CMAKE_COMMAND}
                -DTEST_EXECUTABLE=$<TARGET_FILE:librecad_tests>
                -P ${CMAKE_CURRENT_SOURCE_DIR}/librecad/src/lib/filters/tests/verify_phase_c_tags.cmake)
        set_tests_properties(phase_c_required_tags PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif ()

qt_add_executable(dwg_tarch_test
    librecad/src/lib/filters/tests/dwg_tarch_standalone.cpp
)

target_include_directories(dwg_tarch_test PRIVATE
    ${SHARED_INCLUDES}
)

target_link_libraries(dwg_tarch_test PRIVATE
    librecad_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::PrintSupport
    Qt6::Svg
    Qt6::Widgets
)

target_compile_features(dwg_tarch_test PRIVATE cxx_std_17)
target_compile_definitions(dwg_tarch_test PRIVATE DWGSUPPORT)

# P0 read-level JSON dump oracle (standalone; not a libdxfrw source, so the
# "update libdxfrw.pro too" macOS-CI rule does NOT apply — CMake-only binary).
qt_add_executable(libdxfrw_json_dump
    librecad/src/lib/filters/tests/libdxfrw_json_dump.cpp
)

target_include_directories(libdxfrw_json_dump PRIVATE
    ${SHARED_INCLUDES}
)

target_link_libraries(libdxfrw_json_dump PRIVATE
    librecad_lib
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::PrintSupport
    Qt6::Svg
    Qt6::Widgets
)

target_compile_features(libdxfrw_json_dump PRIVATE cxx_std_17)
target_compile_definitions(libdxfrw_json_dump PRIVATE DWGSUPPORT)

if(BUILD_TESTS)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME librecad_angle_translation_catalogs
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_angle_translation_catalogs.py)
    endif()
    if(Python3_Interpreter_FOUND AND LIBRECAD_REGISTER_CROSS_READ_SMOKE)
        add_test(NAME libdxfrw_cross_read_smoke
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/scripts/libdxfrw_cross_read_smoke.py
                --repo-root ${CMAKE_CURRENT_SOURCE_DIR}
                --dump $<TARGET_FILE:libdxfrw_json_dump>)
        set_tests_properties(libdxfrw_cross_read_smoke PROPERTIES
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    elseif(NOT Python3_Interpreter_FOUND)
        message(STATUS "Python3 interpreter not found; libdxfrw_cross_read_smoke is disabled")
    endif()
endif()
