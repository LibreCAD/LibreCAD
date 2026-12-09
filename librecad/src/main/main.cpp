/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD www.librecad.org
** Copyright (C) 2018 A. Stebich (librecad@mail.lordofbikes.de)
** Copyright (C) 2018 Simon Wells <simonrwells@gmail.com>
** Copyright (C) 2020 Nikita Letov <letovnn@gmail.com>
** Copyright (C) 2015-2016 ravas (github.com/r-a-v-a-s)
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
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
#include <clocale>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <cstdlib>
#include <cstring>

#include <QApplication>
#include <QByteArray>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSplashScreen>
#include <QTimer>
#include <QToolBar>
#include <clocale>

#include "console_command_utils.h"
#include "console_dxf2dwg.h"
#include "console_dxf2pdf.h"
#include "console_dxf2png.h"
#include "lc_application.h"
#include "lc_crash_handler.h"
#include "main.h"

#include "lc_iconcolorsoptions.h"
#include "qc_applicationwindow.h"
#include "qg_dlginitial.h"
#include "rs_debug.h"
#include "rs_fontlist.h"
#include "rs_patternlist.h"
#include "rs_settings.h"
#include "rs_system.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#endif

// default version: if not supplied by during building
#ifndef LC_VERSION
#define LC_VERSION "2.2.2-alpha"
#endif

// The application directory name is stringified, so a quoted value (#3003)
// would put the quotes into every resource path.
static_assert(XSTR(QC_APPDIR)[0] != '"', "define QC_APPDIR without quotes");

// fixme - sand - files - complete refactoring
namespace
{
// To a plain text string to the compiled binary
const std::string g_lcVersion{"LC_VISION=" XSTR(LC_VERSION)};

// update splash for alpha/beta names)
    void updateSplash(const std::unique_ptr<QSplashScreen>& splash);

#ifdef Q_OS_WIN
/**
 * On Windows LibreCAD is a GUI program with no console of its own. A converter
 * (librecad dxf2pdf ...) or --help started from a terminal writes its messages
 * to that terminal; output redirected to a file or a pipe stays where it was
 * sent. Call it before the first Qt message.
 */
void attachToParentConsole() {
    // Without a console window Qt logs to OutputDebugString, even when stderr
    // is a file or a pipe, unless told otherwise before its first message.
    const HANDLE errorHandle = GetStdHandle(STD_ERROR_HANDLE);
    if (errorHandle != nullptr && errorHandle != INVALID_HANDLE_VALUE) {
        const DWORD errorType = GetFileType(errorHandle);
        if (errorType == FILE_TYPE_DISK || errorType == FILE_TYPE_PIPE) {
            qputenv("QT_FORCE_STDERR_LOGGING", "1");
        }
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        return; // started from Explorer, or a console build that has its own
    }
    FILE* reopened = nullptr;
    if (_fileno(stdout) < 0) {
        freopen_s(&reopened, "CONOUT$", "w", stdout);
    }
    if (_fileno(stderr) < 0) {
        freopen_s(&reopened, "CONOUT$", "w", stderr);
    }
}

/**
 * Whether main() will print --help or the list of debug levels (--debug?)
 * and exit. It reads the arguments exactly as main() does, which only parses
 * them after the application, and its first messages, exist.
 */
bool printsHelpText(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        QString argument = QString::fromLocal8Bit(argv[i]);
        if (argument == "--") {
            return false;
        }
        if (argument.compare("-h", Qt::CaseInsensitive) == 0
            || argument.compare("--help", Qt::CaseInsensitive) == 0) {
            return true;
        }
        if (argument.startsWith("-d", Qt::CaseInsensitive) || argument.startsWith("--debug", Qt::CaseInsensitive)) {
            argument.remove(QRegularExpression("^-d"));
            argument.remove(QRegularExpression("^--debug"));
            if (argument.isEmpty() && i + 1 < argc) {
                argument = QString::fromLocal8Bit(argv[++i]); // the level as its own argument
            }
            if (argument.startsWith('?')) {
                return true;
            }
        }
    }
    return false;
}
#endif
}

void showFirstLoadSetupDialog(const bool firstLoad) {
    LC_GROUP_GUARD("Defaults");
    {
        // show initial config dialog:
        if (firstLoad){
            RS_DEBUG->print("main: show initial config dialog..");
            QG_DlgInitial di(nullptr);
            const QPixmap pxm(":/images/intro_librecad.png");
            di.setPixmap(pxm);
            if (di.exec() != 0) {
                QString unit = LC_GET_STR("Unit", "Invalid"); // fixme - sand - what for? review
                unit = LC_GET_STR("Unit", "None");
            }
            RS_DEBUG->print("main: show initial config dialog: OK");
        }
    }
}

int showHelpMessage() {
    qDebug()<<"Usage: librecad [command] <options> <input file>";
    qDebug()<<"";
    qDebug()<<"Commands:";
    qDebug()<<"";
    qDebug()<<"  dxf2pdf\tConvert DXF file(s) to PDF. Use -h for help.";
    qDebug()<<"  dwg2pdf\tConvert DWG file(s) to PDF. Use -h for help.";
    qDebug()<<"  dxf2png\tConvert DXF file(s) to PNG. Use -h for help.";
    qDebug()<<"  dwg2png\tConvert DWG file(s) to PNG. Use -h for help.";
    qDebug()<<"  dxf2svg\tConvert DXF file(s) to SVG. Use -h for help.";
    qDebug()<<"  dwg2svg\tConvert DWG file(s) to SVG. Use -h for help.";
    qDebug()<<"  dxf2dwg\tConvert DXF file(s) to DWG. Use -h for help.";
    qDebug()<<"  dwg2dxf\tConvert DWG file(s) to DXF. Use -h for help.";
    qDebug()<<"";
    qDebug()<<"Options:";
    qDebug()<<"";
    qDebug()<<"  -h, --help\tdisplay this message";
    qDebug()<<"  -d, --debug <level>";
    qDebug()<<"";
    RS_DEBUG->print( RS_Debug::D_NOTHING, "possible debug levels:");
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Nothing", RS_Debug::D_NOTHING);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Critical", RS_Debug::D_CRITICAL);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Error", RS_Debug::D_ERROR);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Warning", RS_Debug::D_WARNING);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Notice", RS_Debug::D_NOTICE);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Informational", RS_Debug::D_INFORMATIONAL);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Debugging", RS_Debug::D_DEBUGGING);
    exit(0);
}

void showDebugSetupHelpMessage() {
    RS_DEBUG->print(RS_Debug::D_NOTHING, "possible debug levels:");
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Nothing", RS_Debug::D_NOTHING);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Critical", RS_Debug::D_CRITICAL);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Error", RS_Debug::D_ERROR);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Warning", RS_Debug::D_WARNING);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Notice", RS_Debug::D_NOTICE);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Informational", RS_Debug::D_INFORMATIONAL);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Debugging", RS_Debug::D_DEBUGGING);
}

void initFontList() {
    RS_DEBUG->print("main: init fontlist..");
    RS_FONTLIST->init();
    RS_DEBUG->print("main: init fontlist: OK");
}

void initPatternList() {
    RS_DEBUG->print("main: init patternlist..");
    RS_PATTERNLIST->init();
    RS_DEBUG->print("main: init patternlist: OK");
}

void loadTranslations() {
    RS_DEBUG->print("main: loading translation..");

    LC_GROUP("Appearance");
    const QString lang = LC_GET_STR("Language", "en");
    const QString langCmd = LC_GET_STR("LanguageCmd", "en");
    LC_GROUP_END();

    RS_SYSTEM->loadTranslation(lang, langCmd);
    RS_DEBUG->print("main: loading translation: OK");
}

void initSystem(char** argv, LC_Application& app) {
    RS_DEBUG->print("param 0: %s", argv[0]);

    const QFileInfo prgInfo( QFile::decodeName(argv[0]) );
    const QString prgDir(prgInfo.absolutePath());

    RS_SYSTEM->init(app.applicationName(), app.applicationVersion(), XSTR(QC_APPDIR), prgDir);
}

void loadFilesOnStartup(QSplashScreen *splash, const QC_ApplicationWindow& appWin, [[maybe_unused]]LC_Application& app, QStringList fileList) {
    RS_DEBUG->print("main: loading files..");
#ifdef __APPLE__
    // get the file list from LC_Application
    fileList << app.fileList();
#endif

    // reopen files that we open during last close of application
    // we'll reopen them if no explicit files to open are provided in command line

    appWin.openFilesOnStartup(fileList, splash);
    RS_DEBUG->print("main: loading files: OK");
}

void loadIconsStylingOptions() {
    LC_IconColorsOptions iconColorsOptions;
    iconColorsOptions.loadSettings();
    iconColorsOptions.applyOptions();
}

int execApplication(LC_Application& app) {
    RS_DEBUG->print("main: entering Qt event loop");
    QCoreApplication::processEvents();

    const int return_code = app.exec();

    RS_DEBUG->print("main: exited Qt event loop");

    // Destroy the singleton
    QC_ApplicationWindow::getAppWindow().reset();
    return return_code;
}

//
bool setupDebugLevel(const char level) {
    switch(level){
        case '?' : {
            showDebugSetupHelpMessage();
            return false;
        }
        case '0' + RS_Debug::D_NOTHING : {
            RS_DEBUG->setLevel(RS_Debug::D_NOTHING);
            break;
        }
        case '0' + RS_Debug::D_CRITICAL : {
            RS_DEBUG->setLevel(RS_Debug::D_CRITICAL);
            break;
        }
        case '0' + RS_Debug::D_ERROR : {
            RS_DEBUG->setLevel(RS_Debug::D_ERROR);
            break;
        }
        case '0' + RS_Debug::D_WARNING : {
            RS_DEBUG->setLevel(RS_Debug::D_WARNING);
            break;
        }
        case '0' + RS_Debug::D_NOTICE : {
            RS_DEBUG->setLevel(RS_Debug::D_NOTICE);
            break;
        }
        case '0' + RS_Debug::D_INFORMATIONAL : {
            RS_DEBUG->setLevel(RS_Debug::D_INFORMATIONAL);
            break;
        }
        case '0' + RS_Debug::D_DEBUGGING : {
            RS_DEBUG->setLevel(RS_Debug::D_DEBUGGING);
            break;
        }
        default : {
            RS_DEBUG->setLevel(RS_Debug::D_DEBUGGING);
            break;
        }
    }
    return true;
}


#define QUICK_TEST_

/**
 * Main. Creates Application window.
 */
 // fixme - sand - refactor and split to several specialized functions
#ifndef BUILD_TESTS

int main(int argc, char** argv) {

#ifdef QUICK_TEST

#    else

    LC_CrashHandler::install();

    // Create compilater's error: this QT macros may be in .pro file only.
    //QT_REQUIRE_VERSION(argc, argv, "6.4");

    // May be this code must be on begin of main.cpp?
    #if QT_VERSION < QT_VERSION_CHECK(6, 4, 0)
        #error "This programm requires Qt6 ver.6.4.0 or higher."
    #endif

    // Check first two arguments in order to decide if we want to run librecad
    // as console dxf2pdf or dxf2png tools. On Linux we can create a link to
    // librecad executable and  name it dxf2pdf. So, we can run either:
    //
    //     librecad dxf2pdf [options] ...
    //
    // or just:
    //
    //     dxf2pdf [options] ...
    //
    QStringList consoleCommands = LC_Console::converterCommandNames();
    consoleCommands.append(QStringLiteral("dwg-admission-report"));
    const LC_Console::CommandContext consoleCommand =
        LC_Console::detectCommand(argc, argv, consoleCommands);
    if (!consoleCommand.commandName.isEmpty()) {
#ifdef Q_OS_WIN
        attachToParentConsole();
#endif
        const QString& command = consoleCommand.commandName;
        if (command == "dxf2pdf")
            return console_dxf2pdf(argc, argv);
        if (command == "dwg2pdf")
            return console_dwg2pdf(argc, argv);
        if (command == "dxf2png")
            return console_dxf2png(argc, argv);
        if (command == "dwg2png")
            return console_dwg2png(argc, argv);
        if (command == "dxf2svg")
            return console_dxf2svg(argc, argv);
        if (command == "dwg2svg")
            return console_dwg2svg(argc, argv);
        if (command == "dxf2dwg")
            return consoleDxf2dwg(argc, argv);
        if (command == "dwg2dxf")
            return consoleDwg2dxf(argc, argv);
        if (command == "dwg-admission-report")
            return consoleDwgAdmissionReport(argc, argv);
    }

#ifdef Q_OS_WIN
    if (printsHelpText(argc, argv)) {
        attachToParentConsole();
    }
#endif

    RS_DEBUG->setLevel(RS_Debug::D_WARNING);

    // Per-monitor DPI rounding policy must be set BEFORE QGuiApplication
    // construction. Qt6's default is PassThrough (full fractional scales
    // honoured); on Windows with 125% / 150% scaling that leaks subpixel
    // metrics into widget layouts and can grow a window 1-2 logical pixels
    // larger than the screen edge would otherwise allow. RoundPreferFloor
    // gives stable integer scales and is the conventional Qt6 hardening.
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::RoundPreferFloor);
#endif

#ifdef Q_OS_LINUX
    const QByteArray xcursorPathEnv = qgetenv("XCURSOR_PATH");
    if (xcursorPathEnv.isEmpty()) {
        const QByteArray defaultPaths = "/usr/share/icons:/usr/local/share/icons:/usr/share/pixmaps";
        qputenv("XCURSOR_PATH", defaultPaths);
    }
#endif


    const auto versionStr = XSTR(LC_VERSION);

    LC_Application app(argc, argv);
    QCoreApplication::setOrganizationName("LibreCAD");
    // Application name is "LibreCAD-<schemaMajor>" so each major release
    // line gets its own QSettings backing store. RS_Settings::init() picks
    // up the prior-major store on first launch and copies it in.
    QCoreApplication::setApplicationName(
        QStringLiteral("LibreCAD-%1").arg(RS_Settings::LC_SETTINGS_SCHEMA_MAJOR));
    QCoreApplication::setApplicationVersion(versionStr);



    // fixme - sand - or just altenative simpler scheme mya be used...
    /*

    QCoreApplication::setApplicationVersion(versionStr);
    QString version(versionStr);
    if (version.contains("alpha") || version.contains("beta")) {
         QCoreApplication::setApplicationName("LibreCAD_DEV");
    }
    else {
      QCoreApplication::setApplicationName("LibreCAD");
    }*/

    // fixme - sand - NEED TO CHECK WHERE lc_svgicons.so is located under linux and mac!!! That's tested for Windows
    const auto appDir = app.applicationDirPath();
    const auto inconEnginesDir = appDir + "/iconengines";
    app.addLibraryPath(inconEnginesDir);

    auto applicationName = app.applicationName();
    RS_Settings::init(app.organizationName(), applicationName);

    QGuiApplication::setDesktopFileName("librecad");

    loadIconsStylingOptions();

    const bool first_load = LC_GET_ONE_BOOL("Startup", "FirstLoad", true);

    bool allowOptions=true;
    QList<int> argClean;

    for (int i=0; i<argc; i++)   {
        QString argstr(argv[i]);
        if(allowOptions&&QString::compare("--", argstr)==0){
            allowOptions=false;
            continue;
        }
        const QString help0("-h"), help1("--help");
        if (allowOptions && (help0.compare(argstr, Qt::CaseInsensitive)==0 ||
                             help1.compare(argstr, Qt::CaseInsensitive)==0 )) {
            return showHelpMessage();
        }
        const QString lpDebugSwitch0("-d"),lpDebugSwitch1("--debug") ;

        if (allowOptions&& (argstr.startsWith(lpDebugSwitch0, Qt::CaseInsensitive) ||
                             argstr.startsWith(lpDebugSwitch1, Qt::CaseInsensitive) )){
            argClean<<i;

            // to control the level of debugging output use --debug with level 0-6, e.g. --debug3
            // for a list of debug levels use --debug?
            // if no level follows, the debugging level is set
            argstr.remove(QRegularExpression("^"+lpDebugSwitch0));
            argstr.remove(QRegularExpression("^"+lpDebugSwitch1));
            char level = '3';
            if(argstr.size()==0){
                if(i+1<argc){
                    if(QRegularExpression(R"(\d*)").match(argv[i+1]).hasMatch()){
                        ++i;
                        qDebug()<<"reading "<<argv[i]<<" as debugging level";
                        level=argv[i][0];
                        argClean<<i;
                    }
                    else {
                        level = '3';
                    }
                }
                else {
                    level = '3'; //default to D_WARNING
                }
            }
            else {
                level = argstr.toStdString()[0];
            }

            if (!setupDebugLevel(level)) {
                return 0;
            }
        }
    }
    initSystem(argv, app);
    showFirstLoadSetupDialog(first_load);

    std::unique_ptr<QSplashScreen> splash;
    const bool show_splash = LC_GET_ONE_BOOL("Startup","ShowSplash", true);

    if (show_splash){
        splash = std::make_unique<QSplashScreen>();
        updateSplash(splash);
        app.processEvents();
        RS_DEBUG->print("main: splashscreen: OK");
    }

    initFontList();
    initPatternList();
    loadTranslations();

    RS_DEBUG->print("main: creating main window..");
    QC_ApplicationWindow& appWin = *QC_ApplicationWindow::getAppWindow();
    const auto& appWindow = QC_ApplicationWindow::getAppWindow();
    if (appWindow != nullptr) {
        appWindow->fireIconsRefresh();
    }
#ifdef __APPLE__
    app.installEventFilter(&appWin);
#endif
    RS_DEBUG->print("main: setting caption");
    QString mainWinTitle = applicationName;

    const bool showVersionInTitle = LC_GET_ONE_BOOL("Startup","ShowVersionInTitle", true);
    if (showVersionInTitle) {
        mainWinTitle = applicationName + " [" + versionStr + "]";
    }

    appWin.setWindowTitle(mainWinTitle);

    RS_DEBUG->print("main: show main window");

    QSettings settings; // fixme - direct invocation of settings
    settings.beginGroup("Defaults");
    if( !settings.contains("UseQtFileOpenDialog")) {
#if defined(__linux__)
        // Default to the Qt-drawn file dialog rather than the native one:
        // on Linux the native dialog has case-insensitive-filter issues (#791).
        settings.setValue("UseQtFileOpenDialog", QVariant(1));
#else
        settings.setValue("UseQtFileOpenDialog", QVariant(0));
#endif
    }
    const bool useQtFileDialog = settings.value("UseQtFileOpenDialog").toBool();
    settings.endGroup();

    // Honor that choice for EVERY file dialog -- including the static
    // QFileDialog::getOpenFileName/getSaveFileName convenience calls, which
    // cannot take a per-dialog option. Affects dialogs created after this point.
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, useQtFileDialog);

    const bool maximize = LC_GET_ONE_BOOL("Startup","Maximize", false);

    appWin.prepareWindowForShow();

#ifdef Q_OS_WIN
    // Let the title bar follow the system dark/light preference
    BOOL darkMode = TRUE;
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD value = 0, size = sizeof(value);
        if (RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr,
                             reinterpret_cast<LPBYTE>(&value), &size) == ERROR_SUCCESS) {
            darkMode = (value == 0) ? TRUE : FALSE;
        }
        RegCloseKey(hKey);
    }
    DwmSetWindowAttribute(reinterpret_cast<HWND>(appWin.winId()),
                          20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &darkMode, sizeof(darkMode));
#endif

    if (maximize || first_load) {
        appWin.showMaximized();
    }
    else {
        appWin.show();
    }

    RS_DEBUG->print("main: set focus");
    appWin.setFocus();
    RS_DEBUG->print("main: creating main window: OK");

    if (splash != nullptr){
        RS_DEBUG->print("main: updating splash");
        splash->raise();
        splash->showMessage(QObject::tr("Loading..."), Qt::AlignRight|Qt::AlignBottom, Qt::black);
        RS_DEBUG->print("main: processing events");
        qApp->processEvents();
        RS_DEBUG->print("main: updating splash: OK");
    }

    // Set LC_NUMERIC so that entering numeric values uses . as the decimal separator
    setlocale(LC_NUMERIC, "C");

    // parse command line arguments that might not need a launched program:
    // fixme - sand - add support of skipping of loading via cmdline flag
    const QStringList fileList = handleArgs(argc, argv, argClean);
    loadFilesOnStartup(splash.get(), appWin, app, fileList);

    appWin.initCompleted();

    if (splash != nullptr) {
        splash->finish(&appWin);
        splash.release();
    }

    LC_GROUP("Startup");
    {
        // fixme - sand - files - add support of command line flag to suppress version check (may be useful for automation)!
        const bool checkForNewVersion = LC_GET_BOOL("CheckForNewVersions", true);
        if (checkForNewVersion) {
            appWin.checkForNewVersion();
        }

        if (first_load){
            LC_SET("FirstLoad", false);
        }
    }
    LC_GROUP_END();

    return execApplication(app);
#    endif
}
#endif // BUILD_TESTS

/**
 * Handles command line arguments that might not require a GUI.
 *
 * @return list of files to load on startup.
 */
QStringList handleArgs(const int argc, char** argv, const QList<int>& argClean){
    RS_DEBUG->print("main: handling args..");
    QStringList ret;

    bool doexit = false;
    for (int i = 1; i < argc; i++) {
        if (argClean.indexOf(i) >= 0) {
            continue;
        }
        const auto localFileName = argv[i];
        if (!QString(localFileName).startsWith("-")) {
            auto decodedName = QFile::decodeName(localFileName);
            QFileInfo fileInfo(decodedName);
            auto absolutePath = fileInfo.absoluteFilePath();
            QString fname = QDir::toNativeSeparators(absolutePath);
            ret.append(fname);
        }
        else if (QString(localFileName) == "--exit") {
            doexit = true;
        }
    }
    if (doexit) {
        exit(0);
    }
    RS_DEBUG->print("main: handling args: OK");
    return ret;
}

namespace {

// Update Splash image to show "ALPHA", "BETA", and "Release Candidate"
QPixmap getSplashImage(const std::unique_ptr<QSplashScreen>& splash, const QString& label);
// Update Splash Screen
    void updateSplash(const std::unique_ptr<QSplashScreen>& splash) {
        if (splash == nullptr) {
            return;
        }

    const QString label = LCReleaseLabel();
        if (label.isEmpty()) {
            return;
        }

        const QPixmap splashImage = getSplashImage(splash, label);
        splash->setPixmap(splashImage);
        splash->setAttribute(Qt::WA_DeleteOnClose);
        splash->show();
        splash->showMessage(QObject::tr("Loading.."),
                            Qt::AlignRight|Qt::AlignBottom, Qt::black);
    }

// Update Splash image to show "ALPHA", "BETA", and "Release Candidate"
    QPixmap getSplashImage(const std::unique_ptr<QSplashScreen>& splash, const QString& label)    {
        if (splash == nullptr) {
            return {};
        }

        auto splashFileName = ":/images/splash_librecad.png";
        if (LC_IconColorsOptions::isDarkColorScheme()) {
            splashFileName = ":/images/splash_librecad_dark.svg";
        }
        QPixmap pixmapSplash(splashFileName);
        QPainter painter(&pixmapSplash);
        const double factorX = pixmapSplash.width()/542.;
        const double factorY = pixmapSplash.height()/337.;
        painter.setPen(QColor(255, 0, 0, 128));
        const QRectF labelRect{QPointF{280.*factorX, 130.*factorY}, QPointF{480.*factorX, 170.*factorY}};
        QFont font;
        font.setPixelSize(static_cast<int>(labelRect.height()) - 2);
        painter.setFont(font);
        painter.drawText(labelRect,Qt::AlignRight, label);
        return pixmapSplash;
    }
}
