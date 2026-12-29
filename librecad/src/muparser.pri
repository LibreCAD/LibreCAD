macx|win32|equals(build_muparser, true)|!packagesExist(muparser) {
    message("Using bundled muparser")
    MUPARSER_DIR = ../../libraries/muparser
    DEPENDPATH += $$MUPARSER_DIR/include $$MUPARSER_DIR/src
    INCLUDEPATH += $$MUPARSER_DIR/include
    !staticlib {
        MUPARSER_ARCHIVE = ../../generated/lib/$${QMAKE_PREFIX_STATICLIB}muparser.$$QMAKE_EXTENSION_STATICLIB
        LIBS += $$MUPARSER_ARCHIVE
        PRE_TARGETDEPS += $$MUPARSER_ARCHIVE
    }
} else {
    message("Using external muparser")
    CONFIG += link_pkgconfig
    PKGCONFIG += muparser
}
