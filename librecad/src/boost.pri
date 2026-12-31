# LibreCAD uses Boost headers only.
exists(custom.pro): include(custom.pro)
exists(custom.pri): include(custom.pri)

unix {
    isEmpty(BOOST_DIR) {
        prefixes = $$INSTALL_PREFIX /usr /usr/local /usr/pkg /opt/local /opt/homebrew /opt/homebrew/Cellar
        for(prefix, prefixes) {
            exists("$$prefix/include/boost/version.hpp") {
                BOOST_DIR = $$prefix
                break()
            }
        }
    }
    BOOST_INCDIR = $$BOOST_DIR/include
}

win32 {
    # Windows installations put boost/ directly under BOOST_DIR.
    BOOST_DIR_ENV = $$(BOOST_DIR)
    !isEmpty(BOOST_DIR_ENV):exists("$$BOOST_DIR_ENV"): BOOST_DIR = $$BOOST_DIR_ENV
    isEmpty(BOOST_DIR): BOOST_DIR = /boost/boost_1_53_0
    BOOST_INCDIR = $$BOOST_DIR
}

!exists("$$BOOST_INCDIR/boost/version.hpp"): error("Boost headers not found in $$BOOST_INCDIR")
INCLUDEPATH += "$$BOOST_INCDIR"
