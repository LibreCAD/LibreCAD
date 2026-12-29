add_librecad_plugin(plotequation plot.cpp plot.h plotdialog.cpp plotdialog.h)
target_link_libraries(plotequation PRIVATE lc_muparser)
