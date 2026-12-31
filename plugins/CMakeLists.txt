function(add_librecad_plugin name)
    # Qt 6.4 ignores source arguments to qt_add_plugin. Add them explicitly
    # so the AppImages contain loadable plugins on Ubuntu 24.04.
    qt_add_plugin(${name} SHARED)
    target_sources(${name} PRIVATE ${ARGN})
    if(WIN32)
        target_sources(${name} PRIVATE plugin.rc)
    endif()
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/librecad/src/plugins")
    target_compile_definitions(${name} PRIVATE DWGSUPPORT)
    target_link_libraries(${name} PRIVATE Qt6::Core Qt6::Widgets)
    install(TARGETS ${name}
        BUNDLE DESTINATION ${LIBRECAD_PLUGIN_INSTALL_DIR}
        LIBRARY DESTINATION ${LIBRECAD_PLUGIN_INSTALL_DIR})
endfunction()

set(PLUGIN_TS_FILES
    plugins_ar.ts
    plugins_ca.ts
    plugins_cs.ts
    plugins_en.ts
    plugins_en_au.ts
    plugins_eo.ts
    plugins_da.ts
    plugins_de.ts
    plugins_el.ts
    plugins_es.ts
    plugins_es_ar.ts
    plugins_es_bo.ts
    plugins_es_cl.ts
    plugins_es_co.ts
    plugins_es_cr.ts
    plugins_es_do.ts
    plugins_es_ec.ts
    plugins_es_gt.ts
    plugins_es_hn.ts
    plugins_es_mx.ts
    plugins_es_ni.ts
    plugins_es_pa.ts
    plugins_es_pe.ts
    plugins_es_pr.ts
    plugins_es_py.ts
    plugins_es_sv.ts
    plugins_es_us.ts
    plugins_es_uy.ts
    plugins_es_ve.ts
    plugins_et.ts
    plugins_eu.ts
    plugins_fi.ts
    plugins_fr.ts
    plugins_gl.ts
    plugins_he.ts
    plugins_hi.ts
    plugins_hu.ts
    plugins_id_id.ts
    plugins_it.ts
    plugins_ja.ts
    plugins_ka.ts
    plugins_ko.ts
    plugins_lo.ts
    plugins_lv.ts
    plugins_mk.ts
    plugins_nl.ts
    plugins_no.ts
    plugins_pa.ts
    plugins_pl.ts
    plugins_pt_br.ts
    plugins_pt_pt.ts
    plugins_ro_ro.ts
    plugins_ru.ts
    plugins_sk.ts
    plugins_sl.ts
    plugins_sq_al.ts
    plugins_sr.ts
    plugins_sr_ba.ts
    plugins_sr_me.ts
    plugins_sr_rs.ts
    plugins_sv.ts
    plugins_ta.ts
    plugins_th.ts
    plugins_tr.ts
    plugins_uk.ts
    plugins_zh_cn.ts
    plugins_zh_tw.ts
   )

add_subdirectory(asciifile)
add_subdirectory(align)
add_subdirectory(divide)
add_subdirectory(list)
add_subdirectory(sameprop)
add_subdirectory(sample)
add_subdirectory(picfile)
add_subdirectory(plotequation)
add_subdirectory(pointstocsv)
add_subdirectory(gear)
# importshp plugin removed in Phase 5 of docs/plan_shp_native_filter.md;
# superseded by the native RS_FilterSHP filter (File->Open path).

list(TRANSFORM PLUGIN_TS_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/ts/")
set(PLUGIN_TS_FILES "${PLUGIN_TS_FILES}" PARENT_SCOPE)
