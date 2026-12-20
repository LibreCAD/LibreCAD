/******************************************************************************
**  libDXFrw - Library to read/write DXF files (ascii & binary)              **
**                                                                           **
**  Copyright (C) 2016-2022 A. Stebich (librecad@mail.lordofbikes.de)        **
**  Copyright (C) 2011-2015 José F. Soriano, rallazz@gmail.com               **
**  Copyright (C) 2026 LibreCAD (librecad.org)                                **
**                                                                           **
**  This library is free software, licensed under the terms of the GNU       **
**  General Public License as published by the Free Software Foundation,     **
**  either version 2 of the License, or (at your option) any later version.  **
**  You should have received a copy of the GNU General Public License        **
**  along with this program.  If not, see <http://www.gnu.org/licenses/>.    **
******************************************************************************/

#include "drw_header.h"
#include <cmath>
#include <cstdio>
#include "intern/dxfreader.h"
#include "intern/dxfwriter.h"
#include "intern/drw_dbg.h"
#include "intern/dwgbuffer.h"
#include "intern/dwgbufferw.h"
#include "intern/dwgsafety.h"
#include "intern/dwg_fixed_handles.h"

DRW_Header::DRW_Header() {
    linetypeCtrl = layerCtrl = styleCtrl = dimstyleCtrl = appidCtrl = 0;
    blockCtrl = viewCtrl = ucsCtrl = vportCtrl = vpEntHeaderCtrl = 0;
    version = DRW::AC1021;
}

void DRW_Header::addComment(std::string c){
    if (!comments.empty())
        comments += '\n';
    comments += c;
}

bool DRW_Header::parseCode(int code, const std::unique_ptr<dxfReader>& reader){
    if (nullptr == curr && 9 != code) {
        DRW_DBG("invalid header code: ");
        DRW_DBG(code);
        DRW_DBG("\n");
        return false;
    }

    switch (code) {
    case 9:
        name = reader->getString();
        if (version < DRW::AC1015 && name == "$DIMUNIT")
            name="$DIMLUNIT";
        storeVar(name, new DRW_Variant());
        break;
    case 1:
        curr->addString(code, reader->getUtf8String());
        if (name =="$ACADVER") {
            reader->setVersion(*curr->content.s, true);
            version = reader->getVersion();
            // An unrecognised $ACADVER is a format error, not an absent
            // version.  Stop before the header callback can publish a
            // partially interpreted document.
            if (reader->getSourceVersion() == DRW::UNKNOWNV)
                return false;
        }
        break;
    case 2:
        curr->addString(code, reader->getUtf8String());
        break;
    case 3:
        curr->addString(code, reader->getUtf8String());
        if (name =="$DWGCODEPAGE") {
            reader->setCodePage(*curr->content.s);
            curr->addString(code, reader->getCodePage());
        }
        break;
    case 6:
        curr->addString(code, reader->getUtf8String());
        break;
    case 7:
        curr->addString(code, reader->getUtf8String());
        break;
    case 8:
        curr->addString(code, reader->getUtf8String());
        break;
    case 10:
        curr->addCoord(code, DRW_Coord(reader->getDouble(), 0.0, 0.0));
        break;
    case 20:
        curr->setCoordY(reader->getDouble());
        break;
    case 30:
        curr->setCoordZ(reader->getDouble());
        break;
    case 40:
        curr->addDouble(code, reader->getDouble());
        break;
    case 50:
        curr->addDouble(code, reader->getDouble());
        break;
    case 62:
        curr->addInt(code, reader->getInt32());
        break;
    case 70:
        curr->addInt(code, reader->getInt32());
        break;
    case 280:
        curr->addInt(code, reader->getInt32());
        break;
    case 290:
        curr->addInt(code, reader->getInt32());
        break;
    case 370:
        curr->addInt(code, reader->getInt32());
        break;
    case 380:
        curr->addInt(code, reader->getInt32());
        break;
    case 390:
        curr->addString(code, reader->getUtf8String());
        break;
    default:
        break;
    }

    return true;
}

void DRW_Header::write(const std::unique_ptr<dxfWriter>& writer, DRW::Version ver){
/*RLZ: TODO complete all vars to AC1024*/
    double varDouble;
    int varInt;
    std::string varStr;
    DRW_Coord varCoord;
    writer->writeString(2, "HEADER");
    writer->writeString(9, "$ACADVER");
    switch (ver) {
    case DRW::AC1006: //unsupported version acad 10
    case DRW::AC1009: //acad 11 & 12
        varStr = "AC1009";
        break;
    case DRW::AC1012: //unsupported version acad 13
    case DRW::AC1014: //acad 14
        varStr = "AC1014";
        break;
    case DRW::AC1015: //acad 2000
        varStr = "AC1015";
        break;
    case DRW::AC1018: //acad 2004
        varStr = "AC1018";
        break;
/*    case DRW::AC1021: //acad 2007
        varStr = "AC1021";
        break;*/
    case DRW::AC1024: //acad 2010
        varStr = "AC1024";
        break;
    case DRW::AC1027: //acad 2013
        varStr = "AC1027";
        break;
    case DRW::AC1032: //acad 2018
        varStr = "AC1032";
        break;
    default: //acad 2007 default version
        varStr = "AC1021";
        break;
    }
    writer->writeString(1, varStr);
    writer->setVersion(varStr, true);

    getStr("$ACADVER", &varStr);
    // $ACADMAINTVER (R2000+) was read then discarded. Emit it; the group code
    // changed from 70 (Int16) to 90 (Int32) in R2018+ (ezdxf headervars.py).
    if (ver > DRW::AC1014) {
        writer->writeString(9, "$ACADMAINTVER");
        int maintVer = 0;
        getInt("$ACADMAINTVER", &maintVer);
        if (ver >= DRW::AC1032)
            writer->writeInt32(90, maintVer);
        else
            writer->writeInt16(70, maintVer);
    }

    if (!getStr("$DWGCODEPAGE", &varStr)) {
        varStr = "ANSI_1252";
    }
    writer->writeString(9, "$DWGCODEPAGE");
    writer->setCodePage(varStr);
    writer->writeString(3, writer->getCodePage() );
    writer->writeString(9, "$INSBASE");
    if (getCoord("$INSBASE", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 0.0);
        writer->writeDouble(20, 0.0);
        writer->writeDouble(30, 0.0);
    }
    writer->writeString(9, "$EXTMIN");
    if (getCoord("$EXTMIN", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 1.0000000000000000E+020);
        writer->writeDouble(20, 1.0000000000000000E+020);
        writer->writeDouble(30, 1.0000000000000000E+020);
    }
    writer->writeString(9, "$EXTMAX");
    if (getCoord("$EXTMAX", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, -1.0000000000000000E+020);
        writer->writeDouble(20, -1.0000000000000000E+020);
        writer->writeDouble(30, -1.0000000000000000E+020);
    }
    writer->writeString(9, "$LIMMIN");
    if (getCoord("$LIMMIN", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
    } else {
        writer->writeDouble(10, 0.0);
        writer->writeDouble(20, 0.0);
    }
    writer->writeString(9, "$LIMMAX");
    if (getCoord("$LIMMAX", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
    } else {
        writer->writeDouble(10, 420.0);
        writer->writeDouble(20, 297.0);
    }
    writer->writeString(9, "$ORTHOMODE");
    if (getInt("$ORTHOMODE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$REGENMODE");
    if (getInt("$REGENMODE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$FILLMODE");
    if (getInt("$FILLMODE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$QTEXTMODE");
    if (getInt("$QTEXTMODE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$MIRRTEXT");
    if (getInt("$MIRRTEXT", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    if (ver == DRW::AC1009){
        writer->writeString(9, "$DRAGMODE");
        if (getInt("$DRAGMODE", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 2);
    }
    writer->writeString(9, "$LTSCALE");
    if (getDouble("$LTSCALE", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 1.0);
    if (ver == DRW::AC1009){
        writer->writeString(9, "$OSMODE");
        if (getInt("$OSMODE", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
    }
    writer->writeString(9, "$ATTMODE");
    if (getInt("$ATTMODE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$TEXTSIZE");
    if (getDouble("$TEXTSIZE", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 2.5);
    writer->writeString(9, "$TRACEWID");
    if (getDouble("$TRACEWID", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 15.68);
    writer->writeString(9, "$TEXTSTYLE");
    if (getStr("$TEXTSTYLE", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(7, varStr);
        else
            writer->writeUtf8String(7, varStr);
    else
        writer->writeString(7, "STANDARD");
    writer->writeString(9, "$CLAYER");
    if (getStr("$CLAYER", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(8, varStr);
        else
            writer->writeUtf8String(8, varStr);
    else
        writer->writeString(8, "0");
    writer->writeString(9, "$CELTYPE");
    if (getStr("$CELTYPE", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(6, varStr);
        else
            writer->writeUtf8String(6, varStr);
    else
        writer->writeString(6, "BYLAYER");
    writer->writeString(9, "$CECOLOR");
    if (getInt("$CECOLOR", &varInt))
        writer->writeInt16(62, varInt);
    else
        writer->writeInt16(62, 256);
    if (ver > DRW::AC1009){
        writer->writeString(9, "$CELTSCALE");
        if (getDouble("$CELTSCALE", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 1.0);
        writer->writeString(9, "$DISPSILH");
        if (getInt("$DISPSILH", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$PELLIPSE");
        if (getInt("$PELLIPSE", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
    }

    writer->writeString(9, "$DIMSCALE");
    if (getDouble("$DIMSCALE", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 2.5);
    writer->writeString(9, "$DIMASZ");
    if (getDouble("$DIMASZ", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 2.5);
    writer->writeString(9, "$DIMEXO");
    if (getDouble("$DIMEXO", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.625);
    writer->writeString(9, "$DIMDLI");
    if (getDouble("$DIMDLI", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 3.75);
    writer->writeString(9, "$DIMRND");
    if (getDouble("$DIMRND", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$DIMDLE");
    if (getDouble("$DIMDLE", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$DIMEXE");
    if (getDouble("$DIMEXE", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 1.25);
    writer->writeString(9, "$DIMTP");
    if (getDouble("$DIMTP", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$DIMTM");
    if (getDouble("$DIMTM", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$DIMTXT");
    if (getDouble("$DIMTXT", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 2.5);
    writer->writeString(9, "$DIMCEN");
    if (getDouble("$DIMCEN", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 2.5);
    writer->writeString(9, "$DIMTSZ");
    if (getDouble("$DIMTSZ", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$DIMTOL");
    if (getInt("$DIMTOL", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMLIM");
    if (getInt("$DIMLIM", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMTIH");
    if (getInt("$DIMTIH", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMTOH");
    if (getInt("$DIMTOH", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMSE1");
    if (getInt("$DIMSE1", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMSE2");
    if (getInt("$DIMSE2", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMTAD");
    if (getInt("$DIMTAD", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$DIMZIN");
    if (getInt("$DIMZIN", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 8);
    writer->writeString(9, "$DIMBLK");
    if (getStr("$DIMBLK", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(1, varStr);
        else
            writer->writeUtf8String(1, varStr);
    else
        writer->writeString(1, "");
    writer->writeString(9, "$DIMASO");
    if (getInt("$DIMASO", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$DIMSHO");
    if (getInt("$DIMSHO", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$DIMPOST");
    if (getStr("$DIMPOST", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(1, varStr);
        else
            writer->writeUtf8String(1, varStr);
    else
        writer->writeString(1, "");
    writer->writeString(9, "$DIMAPOST");
    if (getStr("$DIMAPOST", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(1, varStr);
        else
            writer->writeUtf8String(1, varStr);
    else
        writer->writeString(1, "");
    writer->writeString(9, "$DIMALT");
    if (getInt("$DIMALT", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMALTD");
    if (getInt("$DIMALTD", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 3);
    writer->writeString(9, "$DIMALTF");
    if (getDouble("$DIMALTF", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.03937);
    writer->writeString(9, "$DIMLFAC");
    if (getDouble("$DIMLFAC", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 1.0);
    writer->writeString(9, "$DIMTOFL");
    if (getInt("$DIMTOFL", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$DIMTVP");
    if (getDouble("$DIMTVP", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$DIMTIX");
    if (getInt("$DIMTIX", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMSOXD");
    if (getInt("$DIMSOXD", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMSAH");
    if (getInt("$DIMSAH", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMBLK1");
    if (getStr("$DIMBLK1", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(1, varStr);
        else
            writer->writeUtf8String(1, varStr);
    else
        writer->writeString(1, "");
    writer->writeString(9, "$DIMBLK2");
    if (getStr("$DIMBLK2", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(1, varStr);
        else
            writer->writeUtf8String(1, varStr);
    else
        writer->writeString(1, "");
    writer->writeString(9, "$DIMSTYLE");
    if (getStr("$DIMSTYLE", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(2, varStr);
        else
            writer->writeUtf8String(2, varStr);
    else
        writer->writeString(2, "STANDARD");
    writer->writeString(9, "$DIMCLRD");
    if (getInt("$DIMCLRD", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMCLRE");
    if (getInt("$DIMCLRE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMCLRT");
    if (getInt("$DIMCLRT", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$DIMTFAC");
    if (getDouble("$DIMTFAC", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 1.0);
    writer->writeString(9, "$DIMGAP");
    if (getDouble("$DIMGAP", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.625);
    //post r12 dim vars
    if (ver > DRW::AC1009) {
        writer->writeString(9, "$DIMJUST");
        if (getInt("$DIMJUST", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMSD1");
        if (getInt("$DIMSD1", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMSD2");
        if (getInt("$DIMSD2", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMTOLJ");
        if (getInt("$DIMTOLJ", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMTZIN");
        if (getInt("$DIMTZIN", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 8);
        writer->writeString(9, "$DIMALTZ");
        if (getInt("$DIMALTZ", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMALTTZ");
        if (getInt("$DIMALTTZ", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMUPT");
        if (getInt("$DIMUPT", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMDEC");
        if (getInt("$DIMDEC", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 2);
        writer->writeString(9, "$DIMTDEC");
        if (getInt("$DIMTDEC", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 2);
        writer->writeString(9, "$DIMALTU");
        if (getInt("$DIMALTU", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 2);
        writer->writeString(9, "$DIMALTTD");
        if (getInt("$DIMALTTD", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 3);
        writer->writeString(9, "$DIMTXSTY");
        if (getStr("$DIMTXSTY", &varStr))
            if (ver == DRW::AC1009)
                writer->writeUtf8Caps(7, varStr);
            else
                writer->writeUtf8String(7, varStr);
        else
            writer->writeString(7, "STANDARD");
        writer->writeString(9, "$DIMAUNIT");
        if (getInt("$DIMAUNIT", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMADEC");
        if (getInt("$DIMADEC", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMALTRND");
        if (getDouble("$DIMALTRND", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 0.0);
        writer->writeString(9, "$DIMAZIN");
        if (getInt("$DIMAZIN", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMDSEP");
        if (getInt("$DIMDSEP", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 44);
        writer->writeString(9, "$DIMATFIT");
        if (getInt("$DIMATFIT", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 3);
        writer->writeString(9, "$DIMFRAC");
        if (getInt("$DIMFRAC", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$DIMLDRBLK");
        if (getStr("$DIMLDRBLK", &varStr))
            if (ver == DRW::AC1009)
                writer->writeUtf8Caps(1, varStr);
            else
                writer->writeUtf8String(1, varStr);
        else
            writer->writeString(1, "STANDARD");
    //verify if exist "$DIMLUNIT" or obsolete "$DIMUNIT" (pre v2000)
        if ( !getInt("$DIMLUNIT", &varInt) ){
            if (!getInt("$DIMUNIT", &varInt))
                varInt = 2;
        }
        //verify valid values from 1 to 6
        if (varInt<1 || varInt>6)
            varInt = 2;
        if (ver > DRW::AC1014) {
            writer->writeString(9, "$DIMLUNIT");
            writer->writeInt16(70, varInt);
        } else {
            writer->writeString(9, "$DIMUNIT");
            writer->writeInt16(70, varInt);
        }
        writer->writeString(9, "$DIMLWD");
        if (getInt("$DIMLWD", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, -2);
        writer->writeString(9, "$DIMLWE");
        if (getInt("$DIMLWE", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, -2);
        writer->writeString(9, "$DIMTMOVE");
        if (getInt("$DIMTMOVE", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);

        if (ver > DRW::AC1018) {// and post v2004 dim vars
            writer->writeString(9, "$DIMFXL");
            if (getDouble("$DIMFXL", &varDouble))
                writer->writeDouble(40, varDouble);
            else
                writer->writeDouble(40, 1.0);
            writer->writeString(9, "$DIMFXLON");
            if (getInt("$DIMFXLON", &varInt))
                writer->writeInt16(70, varInt);
            else
                writer->writeInt16(70, 0);
            writer->writeString(9, "$DIMJOGANG");
            if (getDouble("$DIMJOGANG", &varDouble))
                writer->writeDouble(40, varDouble);
            else
                writer->writeDouble(40, 0.7854);
            writer->writeString(9, "$DIMTFILL");
            if (getInt("$DIMTFILL", &varInt))
                writer->writeInt16(70, varInt);
            else
                writer->writeInt16(70, 0);
            writer->writeString(9, "$DIMTFILLCLR");
            if (getInt("$DIMTFILLCLR", &varInt))
                writer->writeInt16(70, varInt);
            else
                writer->writeInt16(70, 0);
            writer->writeString(9, "$DIMARCSYM");
            if (getInt("$DIMARCSYM", &varInt))
                writer->writeInt16(70, varInt);
            else
                writer->writeInt16(70, 0);
            writer->writeString(9, "$DIMLTYPE");
            if (getStr("$DIMLTYPE", &varStr))
                if (ver == DRW::AC1009)
                    writer->writeUtf8Caps(6, varStr);
                else
                    writer->writeUtf8String(6, varStr);
            else
                writer->writeString(6, "");
            writer->writeString(9, "$DIMLTEX1");
            if (getStr("$DIMLTEX1", &varStr))
                if (ver == DRW::AC1009)
                    writer->writeUtf8Caps(6, varStr);
                else
                    writer->writeUtf8String(6, varStr);
            else
                writer->writeString(6, "");
            writer->writeString(9, "$DIMLTEX2");
            if (getStr("$DIMLTEX2", &varStr))
                if (ver == DRW::AC1009)
                    writer->writeUtf8Caps(6, varStr);
                else
                    writer->writeUtf8String(6, varStr);
            else
                writer->writeString(6, "");
            if (ver > DRW::AC1021) {// and post v2007 dim vars
                writer->writeString(9, "$DIMTXTDIRECTION");
                if (getInt("$DIMTXTDIRECTION", &varInt))
                    writer->writeInt16(70, varInt);
                else
                    writer->writeInt16(70, 0);
                writer->writeString(9, "$DIMALTMZF");
                if (getDouble("$DIMALTMZF", &varDouble))
                    writer->writeDouble(40, varDouble);
                else
                    writer->writeDouble(40, 1.0);
                writer->writeString(9, "$DIMALTMZS");
                if (getStr("$DIMALTMZS", &varStr))
                    writer->writeUtf8String(1, varStr);
                else
                    writer->writeString(1, "");
                writer->writeString(9, "$DIMMZF");
                if (getDouble("$DIMMZF", &varDouble))
                    writer->writeDouble(40, varDouble);
                else
                    writer->writeDouble(40, 1.0);
                writer->writeString(9, "$DIMMZS");
                if (getStr("$DIMMZS", &varStr))
                    writer->writeUtf8String(1, varStr);
                else
                    writer->writeString(1, "");
            }
        }// end post v2004 dim vars
    }//end post r12 dim vars

    writer->writeString(9, "$LUNITS");
    if (getInt("$LUNITS", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 2);
    writer->writeString(9, "$LUPREC");
    if (getInt("$LUPREC", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 4);
    writer->writeString(9, "$SKETCHINC");
    if (getDouble("$SKETCHINC", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 1.0);
    writer->writeString(9, "$FILLETRAD");
    if (getDouble("$FILLETRAD", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$AUNITS");
    if (getInt("$AUNITS", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$AUPREC");
    if (getInt("$AUPREC", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 2);
    writer->writeString(9, "$MENU");
    if (getStr("$MENU", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(1, varStr);
        else
            writer->writeUtf8String(1, varStr);
    else
        writer->writeString(1, ".");
    writer->writeString(9, "$TDCREATE");
    if (getDouble("$TDCREATE", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$TDUPDATE");
    if (getDouble("$TDUPDATE", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$TDINDWG");
    if (getDouble("$TDINDWG", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$TDUSRTIMER");
    if (getDouble("$TDUSRTIMER", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$ELEVATION");
    if (getDouble("$ELEVATION", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$PELEVATION");
    if (getDouble("$PELEVATION", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$THICKNESS");
    if (getDouble("$THICKNESS", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$LIMCHECK");
    if (getInt("$LIMCHECK", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    if (ver < DRW::AC1015) {
        writer->writeString(9, "$BLIPMODE");
        if (getInt("$BLIPMODE", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
    }
    writer->writeString(9, "$CHAMFERA");
    if (getDouble("$CHAMFERA", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$CHAMFERB");
    if (getDouble("$CHAMFERB", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    if (ver > DRW::AC1009) {
        writer->writeString(9, "$CHAMFERC");
        if (getDouble("$CHAMFERC", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 0.0);
        writer->writeString(9, "$CHAMFERD");
        if (getDouble("$CHAMFERD", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 0.0);
    }
    writer->writeString(9, "$SKPOLY");
    if (getInt("$SKPOLY", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 0);
    //rlz: todo, times
    writer->writeString(9, "$USRTIMER");
    if (getInt("$USRTIMER", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$ANGBASE");
    if (getDouble("$ANGBASE", &varDouble))
        writer->writeDouble(50, varDouble);
    else
        writer->writeDouble(50, 0.0);
    writer->writeString(9, "$ANGDIR");
    if (getInt("$ANGDIR", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$PDMODE");
    if (getInt("$PDMODE", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 34);
    writer->writeString(9, "$PDSIZE");
    if (getDouble("$PDSIZE", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$PLINEWID");
    if (getDouble("$PLINEWID", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    if (ver < DRW::AC1012) {
        writer->writeString(9, "$COORDS");
        if (getInt("$COORDS", &varInt)) {
            writer->writeInt16(70, varInt);
        } else
            writer->writeInt16(70, 2);
    }
    writer->writeString(9, "$SPLFRAME");
    if (getInt("$SPLFRAME", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$SPLINETYPE");
    if (getInt("$SPLINETYPE", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 2);
    writer->writeString(9, "$SPLINESEGS");
    if (getInt("$SPLINESEGS", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 8);
    if (ver < DRW::AC1012) {
        writer->writeString(9, "$ATTDIA");
        if (getInt("$ATTDIA", &varInt)) {
            writer->writeInt16(70, varInt);
        } else
            writer->writeInt16(70, 1);
        writer->writeString(9, "$ATTREQ");
        if (getInt("$ATTREQ", &varInt)) {
            writer->writeInt16(70, varInt);
        } else
            writer->writeInt16(70, 1);
        writer->writeString(9, "$HANDLING");
        if (getInt("$HANDLING", &varInt)) {
            writer->writeInt16(70, varInt);
        } else
            writer->writeInt16(70, 1);
    }
    writer->writeString(9, "$HANDSEED");
    //RLZ        dxfHex(5, 0xFFFF);
    // Emit $HANDSEED as a fixed-width zero-padded hex placeholder and record the
    // value-field offset so dxfRW can back-patch it with the final handle
    // high-water mark after the OBJECTS section (the header streams first, so the
    // true high-water is not yet known here). handSeed (if pre-set by a DWG-side
    // round-trip) seeds the placeholder; otherwise the legacy 0x20000 ceiling is
    // used and back-patched up if minted/raw handles exceed it.
    {
        std::uint32_t seed = (handSeed != 0) ? handSeed : 0x20000u;
        char buf[kHandseedFieldWidth + 1];
        snprintf(buf, sizeof(buf), "%0*X", kHandseedFieldWidth, seed);
        std::ostream *os = writer->stream();
        std::streampos before = os ? os->tellp() : std::streampos(-1);
        writer->writeString(5, std::string(buf));
        if (os && before != std::streampos(-1)) {
            std::streampos after = os->tellp();
            // ASCII: "  5\n"+value+"\n"; binary: code(2)+value+'\0'. In both the
            // value field is the kHandseedFieldWidth bytes ending one byte before
            // `after`, so the field starts at after-(width+1).
            m_handseedValueOffset =
                after - static_cast<std::streamoff>(kHandseedFieldWidth + 1);
        }
    }
    writer->writeString(9, "$SURFTAB1");
    if (getInt("$SURFTAB1", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 6);
    writer->writeString(9, "$SURFTAB2");
    if (getInt("$SURFTAB2", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 6);
    writer->writeString(9, "$SURFTYPE");
    if (getInt("$SURFTYPE", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 6);
    writer->writeString(9, "$SURFU");
    if (getInt("$SURFU", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 6);
    writer->writeString(9, "$SURFV");
    if (getInt("$SURFV", &varInt)) {
        writer->writeInt16(70, varInt);
    } else
        writer->writeInt16(70, 6);
    if (ver > DRW::AC1009) {
    writer->writeString(9, "$UCSBASE");
    if (getStr("$UCSBASE", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(2, varStr);
        else
            writer->writeUtf8String(2, varStr);
    else
        writer->writeString(2, "");
}
    writer->writeString(9, "$UCSNAME");
    if (getStr("$UCSNAME", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(2, varStr);
        else
            writer->writeUtf8String(2, varStr);
    else
        writer->writeString(2, "");
    writer->writeString(9, "$UCSORG");
    if (getCoord("$UCSORG", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 0.0);
        writer->writeDouble(20, 0.0);
        writer->writeDouble(30, 0.0);
    }
    writer->writeString(9, "$UCSXDIR");
    if (getCoord("$UCSXDIR", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 1.0);
        writer->writeDouble(20, 0.0);
        writer->writeDouble(30, 0.0);
    }
    writer->writeString(9, "$UCSYDIR");
    if (getCoord("$UCSYDIR", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 0.0);
        writer->writeDouble(20, 1.0);
        writer->writeDouble(30, 0.0);
    }
    if (ver > DRW::AC1009) { //begin post r12 UCS vars
        writer->writeString(9, "$UCSORTHOREF");
        if (getStr("$UCSORTHOREF", &varStr))
            if (ver == DRW::AC1009)
                writer->writeUtf8Caps(2, varStr);
            else
                writer->writeUtf8String(2, varStr);
        else
            writer->writeString(2, "");
        writer->writeString(9, "$UCSORTHOVIEW");
        if (getInt("$UCSORTHOVIEW", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$UCSORGTOP");
        if (getCoord("$UCSORGTOP", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$UCSORGBOTTOM");
        if (getCoord("$UCSORGBOTTOM", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$UCSORGLEFT");
        if (getCoord("$UCSORGLEFT", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$UCSORGRIGHT");
        if (getCoord("$UCSORGRIGHT", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$UCSORGFRONT");
        if (getCoord("$UCSORGFRONT", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$UCSORGBACK");
        if (getCoord("$UCSORGBACK", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$PUCSBASE");
        if (getStr("$PUCSBASE", &varStr))
            if (ver == DRW::AC1009)
                writer->writeUtf8Caps(2, varStr);
            else
                writer->writeUtf8String(2, varStr);
        else
            writer->writeString(2, "");
    } //end post r12 UCS vars
    writer->writeString(9, "$PUCSNAME");
    if (getStr("$PUCSNAME", &varStr))
        if (ver == DRW::AC1009)
            writer->writeUtf8Caps(2, varStr);
        else
            writer->writeUtf8String(2, varStr);
    else
        writer->writeString(2, "");
    writer->writeString(9, "$PUCSORG");
    if (getCoord("$PUCSORG", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 0.0);
        writer->writeDouble(20, 0.0);
        writer->writeDouble(30, 0.0);
    }
    writer->writeString(9, "$PUCSXDIR");
    if (getCoord("$PUCSXDIR", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 1.0);
        writer->writeDouble(20, 0.0);
        writer->writeDouble(30, 0.0);
    }
    writer->writeString(9, "$PUCSYDIR");
    if (getCoord("$PUCSYDIR", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 0.0);
        writer->writeDouble(20, 1.0);
        writer->writeDouble(30, 0.0);
    }
    if (ver > DRW::AC1009) { //begin post r12 PUCS vars
        writer->writeString(9, "$PUCSORTHOREF");
        if (getStr("$PUCSORTHOREF", &varStr))
            if (ver == DRW::AC1009)
                writer->writeUtf8Caps(2, varStr);
            else
                writer->writeUtf8String(2, varStr);
        else
            writer->writeString(2, "");
        writer->writeString(9, "$PUCSORTHOVIEW");
        if (getInt("$PUCSORTHOVIEW", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$PUCSORGTOP");
        if (getCoord("$PUCSORGTOP", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$PUCSORGBOTTOM");
        if (getCoord("$PUCSORGBOTTOM", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$PUCSORGLEFT");
        if (getCoord("$PUCSORGLEFT", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$PUCSORGRIGHT");
        if (getCoord("$PUCSORGRIGHT", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$PUCSORGFRONT");
        if (getCoord("$PUCSORGFRONT", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
        writer->writeString(9, "$PUCSORGBACK");
        if (getCoord("$PUCSORGBACK", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
    } //end post r12 PUCS vars

    writer->writeString(9, "$USERI1");
    if (getInt("$USERI1", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$USERI2");
    if (getInt("$USERI2", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$USERI3");
    if (getInt("$USERI3", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$USERI4");
    if (getInt("$USERI4", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$USERI5");
    if (getInt("$USERI5", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$USERR1");
    if (getDouble("$USERR1", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$USERR2");
    if (getDouble("$USERR2", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$USERR3");
    if (getDouble("$USERR3", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$USERR4");
    if (getDouble("$USERR4", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$USERR5");
    if (getDouble("$USERR5", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.0);
    writer->writeString(9, "$WORLDVIEW");
    if (getInt("$WORLDVIEW", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$SHADEDGE");
    if (getInt("$SHADEDGE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 3);
    writer->writeString(9, "$SHADEDIF");
    if (getInt("$SHADEDIF", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 70);
    writer->writeString(9, "$ISOLINES");
    if (getInt("$ISOLINES", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 4);
    writer->writeString(9, "$FACETRES");
    if (getDouble("$FACETRES", &varDouble))
        writer->writeDouble(40, varDouble);
    else
        writer->writeDouble(40, 0.5);
    writer->writeString(9, "$TEXTQLTY");
    if (getInt("$TEXTQLTY", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 50);
    writer->writeString(9, "$TILEMODE");
    if (getInt("$TILEMODE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$MAXACTVP");
    if (getInt("$MAXACTVP", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 64);
    if (ver > DRW::AC1009) { //begin post r12 PUCS vars
        writer->writeString(9, "$PINSBASE");
        if (getCoord("$PINSBASE", &varCoord)) {
            writer->writeDouble(10, varCoord.x);
            writer->writeDouble(20, varCoord.y);
            writer->writeDouble(30, varCoord.z);
        } else {
            writer->writeDouble(10, 0.0);
            writer->writeDouble(20, 0.0);
            writer->writeDouble(30, 0.0);
        }
    }
    writer->writeString(9, "$PLIMCHECK");
    if (getInt("$PLIMCHECK", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$PEXTMIN");
    if (getCoord("$PEXTMIN", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 0.0);
        writer->writeDouble(20, 0.0);
        writer->writeDouble(30, 0.0);
    }
    writer->writeString(9, "$PEXTMAX");
    if (getCoord("$PEXTMAX", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
        writer->writeDouble(30, varCoord.z);
    } else {
        writer->writeDouble(10, 0.0);
        writer->writeDouble(20, 0.0);
        writer->writeDouble(30, 0.0);
    }

/* RLZ: moved to active VPORT, but can write in header if present*/
    if (getInt("$GRIDMODE", &varInt)) {
        writer->writeString(9, "$GRIDMODE");
        writer->writeInt16(70, varInt);
    }
    if (getInt("$SNAPSTYLE", &varInt)) {
        writer->writeString(9, "$SNAPSTYLE");
        writer->writeInt16(70, varInt);
    }
    if (getCoord("$GRIDUNIT", &varCoord)) {
        writer->writeString(9, "$GRIDUNIT");
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
    }
    if (getCoord("$VIEWCTR", &varCoord)) {
        writer->writeString(9, "$VIEWCTR");
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
    }
/* RLZ: moved to active VPORT, but can write in header if present*/

    writer->writeString(9, "$PLIMMIN");
    if (getCoord("$PLIMMIN", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
    } else {
        writer->writeDouble(10, 0.0);
        writer->writeDouble(20, 0.0);
    }
    writer->writeString(9, "$PLIMMAX");
    if (getCoord("$PLIMMAX", &varCoord)) {
        writer->writeDouble(10, varCoord.x);
        writer->writeDouble(20, varCoord.y);
    } else {
        writer->writeDouble(10, 297.0);
        writer->writeDouble(20, 210.0);
    }
    writer->writeString(9, "$UNITMODE");
    if (getInt("$UNITMODE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$VISRETAIN");
    if (getInt("$VISRETAIN", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    writer->writeString(9, "$PLINEGEN");
    if (getInt("$PLINEGEN", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 0);
    writer->writeString(9, "$PSLTSCALE");
    if (getInt("$PSLTSCALE", &varInt))
        writer->writeInt16(70, varInt);
    else
        writer->writeInt16(70, 1);
    if (ver > DRW::AC1009){//start port r12 vars
        writer->writeString(9, "$TREEDEPTH");
        if (getInt("$TREEDEPTH", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 3020);
        writer->writeString(9, "$CMLSTYLE");
        if (getStr("$CMLSTYLE", &varStr))
            if (ver == DRW::AC1009)
                writer->writeUtf8Caps(2, varStr);
            else
                writer->writeUtf8String(2, varStr);
        else
            writer->writeString(2, "Standard");
        writer->writeString(9, "$CMLJUST");
        if (getInt("$CMLJUST", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 0);
        writer->writeString(9, "$CMLSCALE");
        if (getDouble("$CMLSCALE", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 20.0);
        writer->writeString(9, "$PROXYGRAPHICS");
        if (getInt("$PROXYGRAPHICS", &varInt) || getInt("$PROXIGRAPHICS", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 1);
        int insunits {Units::None};
        getInt("$INSUNITS", &insunits);     // get $INSUNITS now to evaluate $MEASUREMENT
        int measurementValue = measurement(insunits);
        if (getInt("$MEASUREMENT", &varInt))
            measurementValue = varInt;
        writer->writeString(9, "$MEASUREMENT");
        writer->writeInt16(70, measurementValue);
        writer->writeString(9, "$CELWEIGHT");
        if (getInt("$CELWEIGHT", &varInt))
            writer->writeInt16(370, varInt);
        else
            writer->writeInt16(370, -1);
        writer->writeString(9, "$ENDCAPS");
        if (getInt("$ENDCAPS", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 0);
        writer->writeString(9, "$JOINSTYLE");
        if (getInt("$JOINSTYLE", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 0);
        writer->writeString(9, "$LWDISPLAY"); //RLZ bool flag, verify in bin version
        if (getInt("$LWDISPLAY", &varInt))
            writer->writeBool(290, varInt != 0);
        else
            writer->writeBool(290, false);
        if (ver > DRW::AC1014) {
            writer->writeString(9, "$INSUNITS");
            writer->writeInt16(70, insunits);       // already fetched above for $MEASUREMENT
        }
        writer->writeString(9, "$HYPERLINKBASE");
        if (getStr("$HYPERLINKBASE", &varStr))
            if (ver == DRW::AC1009)
                writer->writeUtf8Caps(1, varStr);
            else
                writer->writeUtf8String(1, varStr);
        else
            writer->writeString(1, "");
        writer->writeString(9, "$STYLESHEET");
        if (getStr("$STYLESHEET", &varStr))
            if (ver == DRW::AC1009)
                writer->writeUtf8Caps(1, varStr);
            else
                writer->writeUtf8String(1, varStr);
        else
            writer->writeString(1, "");
        writer->writeString(9, "$XEDIT"); //RLZ bool flag, verify in bin version
        if (getInt("$XEDIT", &varInt))
            writer->writeBool(290, varInt != 0);
        else
            writer->writeBool(290, true);
        writer->writeString(9, "$CEPSNTYPE");
        if (getInt("$CEPSNTYPE", &varInt))
            writer->writeInt16(380, varInt);
        else
            writer->writeInt16(380, 0);
        writer->writeString(9, "$PSTYLEMODE"); //RLZ bool flag, verify in bin version
        if (getInt("$PSTYLEMODE", &varInt))
            writer->writeBool(290, varInt != 0);
        else
            writer->writeBool(290, true);
        if (ver > DRW::AC1014) {
            static const std::string nullGuid = "{00000000-0000-0000-0000-000000000000}";
            writer->writeString(9, "$FINGERPRINTGUID");
            if (getStr("$FINGERPRINTGUID", &varStr))
                writer->writeUtf8String(2, varStr);
            else
                writer->writeString(2, nullGuid);
            writer->writeString(9, "$VERSIONGUID");
            if (getStr("$VERSIONGUID", &varStr))
                writer->writeUtf8String(2, varStr);
            else
                writer->writeString(2, nullGuid);
        }
        if (ver > DRW::AC1014) {
            writer->writeString(9, "$EXTNAMES");
            writer->writeBool(290, !getInt("$EXTNAMES", &varInt) || varInt != 0);
        }
        writer->writeString(9, "$PSVPSCALE");
        if (getDouble("$PSVPSCALE", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 0.0);
        writer->writeString(9, "$TSTACKALIGN");
        if (getInt("$TSTACKALIGN", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 1);
        writer->writeString(9, "$TSTACKSIZE");
        if (getInt("$TSTACKSIZE", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 70);
        writer->writeString(9, "$OLESTARTUP"); //RLZ bool flag, verify in bin version
        if (getInt("$OLESTARTUP", &varInt))
            writer->writeBool(290, varInt != 0);
        else
            writer->writeBool(290, false);
    }
    if (ver > DRW::AC1015) {// and post v2004 vars
        writer->writeString(9, "$SORTENTS");
        if (getInt("$SORTENTS", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 127);
        writer->writeString(9, "$INDEXCTL");
        if (getInt("$INDEXCTL", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 0);
        writer->writeString(9, "$HIDETEXT");
        if (getInt("$HIDETEXT", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 1);
        writer->writeString(9, "$XCLIPFRAME"); //RLZ bool flag, verify in bin version
        if (ver > DRW::AC1021) {
            if (getInt("$XCLIPFRAME", &varInt))
                writer->writeInt16(280, varInt);
            else
                writer->writeInt16(280, 0);
        } else {
            if (getInt("$XCLIPFRAME", &varInt))
                writer->writeBool(290, varInt != 0);
            else
                writer->writeBool(290, false);
        }
        writer->writeString(9, "$HALOGAP");
        if (getInt("$HALOGAP", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 0);
        writer->writeString(9, "$OBSCOLOR");
        if (getInt("$OBSCOLOR", &varInt) || getInt("$OBSCUREDCOLOR", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 257);
        writer->writeString(9, "$OBSLTYPE");
        if (getInt("$OBSLTYPE", &varInt) || getInt("$OBSCUREDLTYPE", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 0);
        writer->writeString(9, "$INTERSECTIONDISPLAY");
        if (getInt("$INTERSECTIONDISPLAY", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 0);
        writer->writeString(9, "$INTERSECTIONCOLOR");
        if (getInt("$INTERSECTIONCOLOR", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 257);
        writer->writeString(9, "$DIMASSOC");
        if (getInt("$DIMASSOC", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 1);
        writer->writeString(9, "$PROJECTNAME");
        if (getStr("$PROJECTNAME", &varStr))
            writer->writeUtf8String(1, varStr);
        else
            writer->writeString(1, "");
    }
    if (ver > DRW::AC1018) {// and post v2007 vars
        writer->writeString(9, "$CAMERADISPLAY"); //RLZ bool flag, verify in bin version
        if (getInt("$CAMERADISPLAY", &varInt))
            writer->writeBool(290, varInt != 0);
        else
            writer->writeBool(290, false);
        writer->writeString(9, "$LENSLENGTH");
        if (getDouble("$LENSLENGTH", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 50.0);
        writer->writeString(9, "$CAMERAHEIGHT");
        if (getDouble("$CAMERAHEIGHT", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 0.0);
        writer->writeString(9, "$STEPSPERSEC");
        if (getDouble("$STEPSPERSEC", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 2.0);
        writer->writeString(9, "$STEPSIZE");
        if (getDouble("$STEPSIZE", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 50.0);
        writer->writeString(9, "$3DDWFPREC");
        if (getDouble("$3DDWFPREC", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 2.0);
        writer->writeString(9, "$PSOLWIDTH");
        if (getDouble("$PSOLWIDTH", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 5.0);
        writer->writeString(9, "$PSOLHEIGHT");
        if (getDouble("$PSOLHEIGHT", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 80.0);
        writer->writeString(9, "$LOFTANG1");
        if (getDouble("$LOFTANG1", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, M_PI_2);
        writer->writeString(9, "$LOFTANG2");
        if (getDouble("$LOFTANG2", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, M_PI_2);
        writer->writeString(9, "$LOFTMAG1");
        if (getDouble("$LOFTMAG1", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 0.0);
        writer->writeString(9, "$LOFTMAG2");
        if (getDouble("$LOFTMAG2", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 0.0);
        writer->writeString(9, "$LOFTPARAM");
        if (getInt("$LOFTPARAM", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, 7);
        writer->writeString(9, "$LOFTNORMALS");
        if (getInt("$LOFTNORMALS", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 1);
        writer->writeString(9, "$LATITUDE");
        if (getDouble("$LATITUDE", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 1.0);
        writer->writeString(9, "$LONGITUDE");
        if (getDouble("$LONGITUDE", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 1.0);
        writer->writeString(9, "$NORTHDIRECTION");
        if (getDouble("$NORTHDIRECTION", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 0.0);
        writer->writeString(9, "$TIMEZONE");
        if (getInt("$TIMEZONE", &varInt))
            writer->writeInt16(70, varInt);
        else
            writer->writeInt16(70, -8000);
        writer->writeString(9, "$LIGHTGLYPHDISPLAY");
        if (getInt("$LIGHTGLYPHDISPLAY", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 1);
        writer->writeString(9, "$TILEMODELIGHTSYNCH");
        if (getInt("$TILEMODELIGHTSYNCH", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 1);
    //$CMATERIAL is a handle
        writer->writeString(9, "$SOLIDHIST");
        if (getInt("$SOLIDHIST", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 1);
        writer->writeString(9, "$SHOWHIST");
        if (getInt("$SHOWHIST", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 1);
        writer->writeString(9, "$DWFFRAME");
        if (getInt("$DWFFRAME", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 2);
        writer->writeString(9, "$DGNFRAME");
        if (getInt("$DGNFRAME", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 0);
        writer->writeString(9, "$REALWORLDSCALE"); //RLZ bool flag, verify in bin version
        if (getInt("$REALWORLDSCALE", &varInt))
            writer->writeBool(290, varInt != 0);
        else
            writer->writeBool(290, true);
        writer->writeString(9, "$INTERFERECOLOR");
        if (getInt("$INTERFERECOLOR", &varInt))
            writer->writeInt16(62, varInt);
        else
            writer->writeInt16(62, 1);
        //$INTERFEREOBJVS is a handle
        //$INTERFEREVPVS is a handle
        writer->writeString(9, "$CSHADOW");
        if (getInt("$CSHADOW", &varInt))
            writer->writeInt16(280, varInt);
        else
            writer->writeInt16(280, 0);
        writer->writeString(9, "$SHADOWPLANELOCATION");
        if (getDouble("$SHADOWPLANELOCATION", &varDouble))
            writer->writeDouble(40, varDouble);
        else
            writer->writeDouble(40, 0.0);
    }

#ifdef DRW_DBG
    for ( auto it=vars.begin() ; it != vars.end(); ++it ){
        DRW_DBG((*it).first); DRW_DBG("\n");
    }
#endif
}

void DRW_Header::addDouble(std::string key, double value, int code){
    storeVar(key, new DRW_Variant(code, value));
}

void DRW_Header::addInt(std::string key, int value, int code){
    storeVar(key, new DRW_Variant(code, value));
}

void DRW_Header::addStr(std::string key, std::string value, int code){
    storeVar(key, new DRW_Variant(code, value));
}

void DRW_Header::addCoord(std::string key, DRW_Coord value, int code){
    storeVar(key, new DRW_Variant(code, value));
}

// Mirror the DWG-encoder findVar() convention: DXF reader stores "$NAME" keys,
// DWG parser stores bare "NAME" keys.  Try the queried form first; if not
// found, try the alternate ($-stripped or $-added) form so both read paths
// can feed the DXF writer without key-convention mismatches.
static auto varFindAlternate(std::unordered_map<std::string, DRW_Variant*>& vars,
                             const std::string& key)
    -> std::unordered_map<std::string, DRW_Variant*>::iterator
{
    auto it = vars.find(key);
    if (it != vars.end())
        return it;
    std::string alt = (!key.empty() && key[0] == '$') ? key.substr(1) : ("$" + key);
    return vars.find(alt);
}

bool DRW_Header::getDouble(std::string key, double *varDouble){
    bool result = false;
    auto it = varFindAlternate(vars, key);
    if (it != vars.end()) {
        DRW_Variant *var = (*it).second;
        if (var != nullptr && var->type() == DRW_Variant::DOUBLE) {
            *varDouble = var->content.d;
            result = true;
        }
        delete var;
        vars.erase(it);
    }
    return result;
}

bool DRW_Header::getInt(std::string key, int *varInt){
    bool result = false;
    auto it = varFindAlternate(vars, key);
    if (it != vars.end()) {
        DRW_Variant *var = (*it).second;
        if (var != nullptr && var->type() == DRW_Variant::INTEGER) {
            *varInt = var->content.i;
            result = true;
        }
        delete var;
        vars.erase(it);
    }
    return result;
}

bool DRW_Header::getStr(std::string key, std::string *varStr){
    bool result = false;
    auto it = varFindAlternate(vars, key);
    if (it != vars.end()) {
        DRW_Variant *var = (*it).second;
        if (var != nullptr && var->type() == DRW_Variant::STRING) {
            *varStr = *var->content.s;
            result = true;
        }
        delete var;
        vars.erase(it);
    }
    return result;
}

bool DRW_Header::getCoord(std::string key, DRW_Coord *varCoord){
    bool result = false;
    auto it = varFindAlternate(vars, key);
    if (it != vars.end()) {
        DRW_Variant *var = (*it).second;
        if (var != nullptr && var->type() == DRW_Variant::COORD) {
            *varCoord = *var->content.v;
            result = true;
        }
        delete var;
        vars.erase(it);
    }
    return result;
}

bool DRW_Header::parseDwg(DRW::Version version, dwgBuffer *buf,
                          dwgBuffer *hBbuf,
                          std::uint8_t maintenanceVersion) {
    if (buf == nullptr || hBbuf == nullptr)
        return false;

    // Header parsing fills owning raw-pointer maps through a legacy layout.
    // Publish none of that state when a malformed input or allocation
    // exception interrupts the implementation below.
    clearVars();
    curr = nullptr;
    name.clear();
    try {
        const bool parsed = parseDwgImpl(version, buf, hBbuf,
                                         maintenanceVersion);
        const bool valid = parsed && buf->isGood() && hBbuf->isGood();
        if (!valid) {
            clearVars();
            curr = nullptr;
            name.clear();
        }
        return valid;
    } catch (...) {
        clearVars();
        curr = nullptr;
        name.clear();
        buf->invalidate();
        if (hBbuf != buf)
            hBbuf->invalidate();
        return false;
    }
}

bool DRW_Header::parseDwgImpl(DRW::Version version, dwgBuffer *buf,
                              dwgBuffer *hBbuf,
                              std::uint8_t maintenanceVersion) {
    bool result = true;
    const std::uint64_t headerStart = buf->getPosition();
    std::uint32_t size = buf->getRawLong32();
    std::uint32_t bitSize = 0;
    std::uint64_t endBitPos = 160; //start bit: 16 sentinel + 4 size
    DRW_DBG("\nbyte size of data: "); DRW_DBG(size);
    if ((DRW::AC1024 <= version && 3 < maintenanceVersion)
        || DRW::AC1032 <= version) { //2010+ MV>3
        std::uint32_t hSize = buf->getRawLong32();
        endBitPos += 32; //start bit: + 4 height size
        DRW_DBG("\n2010+ & MV> 3, height 32b: "); DRW_DBG(hSize);
    }
//RLZ TODO add $ACADVER var & $DWGCODEPAGE & $MEASUREMENT
//RLZ TODO EN 2000 falta $CELWEIGHT, $ENDCAPS, $EXTNAMES $JOINSTYLE $LWDISPLAY $PSTYLEMODE $TDUCREATE  $TDUUPDATE $XEDIT

    //bit size of data needed to locate start of string stream in 2007+
    //and mark the start of handle stream
    //header is one object reads data and continue read strings ???
    if (version > DRW::AC1018) {//2007+
        bitSize = buf->getRawLong32();
        DRW_DBG("\nsize in bits: "); DRW_DBG(bitSize);
        endBitPos += bitSize;
        hBbuf->setPosition(endBitPos >>3);
        hBbuf->setBitPos(endBitPos&7);
    }

    if (version > DRW::AC1024) {//2013+
        std::uint64_t requiredVersions = buf->getBitLongLong();
        DRW_DBG("\nREQUIREDVERSIONS var: "); DRW_DBG(requiredVersions);
    }
    DRW_DBG("\nUnknown1: "); DRW_DBG(buf->getBitDouble());
    DRW_DBG("\nUnknown2: "); DRW_DBG(buf->getBitDouble());
    DRW_DBG("\nUnknown3: "); DRW_DBG(buf->getBitDouble());
    DRW_DBG("\nUnknown4: "); DRW_DBG(buf->getBitDouble());
    if (version < DRW::AC1021) {//2007-
        DRW_DBG("\nUnknown text1: "); DRW_DBG(buf->getCP8Text());
        DRW_DBG("\nUnknown text2: "); DRW_DBG(buf->getCP8Text());
        DRW_DBG("\nUnknown text3: "); DRW_DBG(buf->getCP8Text());
        DRW_DBG("\nUnknown text4: "); DRW_DBG(buf->getCP8Text());
    }
    DRW_DBG("\nUnknown long1 (24L): "); DRW_DBG(buf->getBitLong());
    DRW_DBG("\nUnknown long2 (0L): "); DRW_DBG(buf->getBitLong());
    if (version < DRW::AC1015) {//pre 2000
        DRW_DBG("\nUnknown short (0): "); DRW_DBG(buf->getBitShort());
    }
    if (version < DRW::AC1018) {//pre 2004
        dwgHandle hcv = hBbuf->getHandle();
        DRW_DBG("\nhandle of current view: "); DRW_DBGHL(hcv.code, hcv.size, hcv.ref);
    }
    storeVar("DIMASO", new DRW_Variant(70, buf->getBit()));
    storeVar("DIMSHO", new DRW_Variant(70, buf->getBit()));
    if (version < DRW::AC1015) {//pre 2000
        storeVar("DIMSAV", new DRW_Variant(70, buf->getBit()));
    }
    storeVar("PLINEGEN", new DRW_Variant(70, buf->getBit()));
    storeVar("ORTHOMODE", new DRW_Variant(70, buf->getBit()));
    storeVar("REGENMODE", new DRW_Variant(70, buf->getBit()));
    storeVar("FILLMODE", new DRW_Variant(70, buf->getBit()));
    storeVar("QTEXTMODE", new DRW_Variant(70, buf->getBit()));
    storeVar("PSLTSCALE", new DRW_Variant(70, buf->getBit()));
    storeVar("LIMCHECK", new DRW_Variant(70, buf->getBit()));
    if (version < DRW::AC1015) {//pre 2000
        storeVar("BLIPMODE", new DRW_Variant(70, buf->getBit()));
    }
    if (version > DRW::AC1015) {//2004+
         DRW_DBG("\nUndocumented: "); DRW_DBG(buf->getBit());
    }
    storeVar("USRTIMER", new DRW_Variant(70, buf->getBit()));
    storeVar("SKPOLY", new DRW_Variant(70, buf->getBit()));
    storeVar("ANGDIR", new DRW_Variant(70, buf->getBit()));
    storeVar("SPLFRAME", new DRW_Variant(70, buf->getBit()));
    if (version < DRW::AC1015) {//pre 2000
        storeVar("ATTREQ", new DRW_Variant(70, buf->getBit()));
        storeVar("ATTDIA", new DRW_Variant(70, buf->getBit()));
    }
    storeVar("MIRRTEXT", new DRW_Variant(70, buf->getBit()));
    storeVar("WORLDVIEW", new DRW_Variant(70, buf->getBit()));
    if (version < DRW::AC1015) {//pre 2000
        storeVar("WIREFRAME", new DRW_Variant(70, buf->getBit()));
    }
    storeVar("TILEMODE", new DRW_Variant(70, buf->getBit()));
    storeVar("PLIMCHECK", new DRW_Variant(70, buf->getBit()));
    storeVar("VISRETAIN", new DRW_Variant(70, buf->getBit()));
    if (version < DRW::AC1015) {//pre 2000
        storeVar("DELOBJ", new DRW_Variant(70, buf->getBit()));
    }
    storeVar("DISPSILH", new DRW_Variant(70, buf->getBit()));
    storeVar("PELLIPSE", new DRW_Variant(70, buf->getBit()));
    storeVar("PROXIGRAPHICS", new DRW_Variant(70, buf->getBitShort()));//RLZ short or bit??
    if (version < DRW::AC1015) {//pre 2000
        storeVar("DRAGMODE", new DRW_Variant(70, buf->getBitShort()));//RLZ short or bit??
    }
    storeVar("TREEDEPTH", new DRW_Variant(70, buf->getBitShort()));//RLZ short or bit??
    storeVar("LUNITS", new DRW_Variant(70, buf->getBitShort()));
    storeVar("LUPREC", new DRW_Variant(70, buf->getBitShort()));
    storeVar("AUNITS", new DRW_Variant(70, buf->getBitShort()));
    storeVar("AUPREC", new DRW_Variant(70, buf->getBitShort()));
    if (version < DRW::AC1015) {//pre 2000
        storeVar("OSMODE", new DRW_Variant(70, buf->getBitShort()));
    }
    storeVar("ATTMODE", new DRW_Variant(70, buf->getBitShort()));
    if (version < DRW::AC1015) {//pre 2000
        storeVar("COORDS", new DRW_Variant(70, buf->getBitShort()));
    }
    storeVar("PDMODE", new DRW_Variant(70, buf->getBitShort()));
    if (version < DRW::AC1015) {//pre 2000
        storeVar("PICKSTYLE", new DRW_Variant(70, buf->getBitShort()));
    }
    if (version > DRW::AC1015) {//2004+
         DRW_DBG("\nUnknown long 1: "); DRW_DBG(buf->getBitLong());
         DRW_DBG("\nUnknown long 2: "); DRW_DBG(buf->getBitLong());
         DRW_DBG("\nUnknown long 3: "); DRW_DBG(buf->getBitLong());
    }
    storeVar("USERI1", new DRW_Variant(70, buf->getBitShort()));
    storeVar("USERI2", new DRW_Variant(70, buf->getBitShort()));
    storeVar("USERI3", new DRW_Variant(70, buf->getBitShort()));
    storeVar("USERI4", new DRW_Variant(70, buf->getBitShort()));
    storeVar("USERI5", new DRW_Variant(70, buf->getBitShort()));
    storeVar("SPLINESEGS", new DRW_Variant(70, buf->getBitShort()));
    storeVar("SURFU", new DRW_Variant(70, buf->getBitShort()));
    storeVar("SURFV", new DRW_Variant(70, buf->getBitShort()));
    storeVar("SURFTYPE", new DRW_Variant(70, buf->getBitShort()));
    storeVar("SURFTAB1", new DRW_Variant(70, buf->getBitShort()));
    storeVar("SURFTAB2", new DRW_Variant(70, buf->getBitShort()));
    storeVar("SPLINETYPE", new DRW_Variant(70, buf->getBitShort()));
    storeVar("SHADEDGE", new DRW_Variant(70, buf->getBitShort()));
    storeVar("SHADEDIF", new DRW_Variant(70, buf->getBitShort()));
    storeVar("UNITMODE", new DRW_Variant(70, buf->getBitShort()));
    storeVar("MAXACTVP", new DRW_Variant(70, buf->getBitShort()));
    storeVar("ISOLINES", new DRW_Variant(70, buf->getBitShort()));//////////////////
    storeVar("CMLJUST", new DRW_Variant(70, buf->getBitShort()));
    storeVar("TEXTQLTY", new DRW_Variant(70, buf->getBitShort()));/////////////////////
    storeVar("LTSCALE", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("TEXTSIZE", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("TRACEWID", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("SKETCHINC", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("FILLETRAD", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("THICKNESS", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("ANGBASE", new DRW_Variant(50, buf->getBitDouble()));
    storeVar("PDSIZE", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("PLINEWID", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("USERR1", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("USERR2", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("USERR3", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("USERR4", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("USERR5", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("CHAMFERA", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("CHAMFERB", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("CHAMFERC", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("CHAMFERD", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("FACETRES", new DRW_Variant(40, buf->getBitDouble()));/////////////////////////
    storeVar("CMLSCALE", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("CELTSCALE", new DRW_Variant(40, buf->getBitDouble()));
    if (version < DRW::AC1021) {//2004-
        storeVar("MENU", new DRW_Variant(1, buf->getCP8Text()));
    }
    // DWG header time variables are stored as two 32-bit ints: julian day +
    // milliseconds since midnight UTC.  DXF/DXF-API convention is the canonical
    // double `julianDay + msec/86_400_000.0`, so combine them with that ratio
    // (NOT the historic "divide by 10 until <1" loop, which produced lossy
    // and non-deterministic noise for any wall-clock time).
    // Keep kMsecPerDay inside the lambda: MSVC rejects uncaptured constexpr
    // locals in C++17 lambdas (error C3493).
    auto readJulianDate = [buf]() {
        constexpr double kMsecPerDay = 86400000.0;
        const std::int32_t day = buf->getBitLong();
        const std::int32_t msec = buf->getBitLong();
        return static_cast<double>(day) + static_cast<double>(msec) / kMsecPerDay;
    };
    storeVar("TDCREATE", new DRW_Variant(40, readJulianDate()));
    storeVar("TDUPDATE", new DRW_Variant(40, readJulianDate()));
    if (version > DRW::AC1015) {//2004+
         DRW_DBG("\nUnknown long 4: "); DRW_DBG(buf->getBitLong());
         DRW_DBG("\nUnknown long 5: "); DRW_DBG(buf->getBitLong());
         DRW_DBG("\nUnknown long 6: "); DRW_DBG(buf->getBitLong());
    }
    storeVar("TDINDWG", new DRW_Variant(40, readJulianDate()));
    storeVar("TDUSRTIMER", new DRW_Variant(40, readJulianDate()));
    storeVar("CECOLOR", new DRW_Variant(62, buf->getCmColor(version)));//RLZ: TODO read CMC or EMC color
    dwgHandle HANDSEED = buf->getHandle();//always present in data stream
    DRW_DBG("\nHANDSEED: "); DRW_DBGHL(HANDSEED.code, HANDSEED.size, HANDSEED.ref);
    handSeed = HANDSEED.ref;
    dwgHandle CLAYER = hBbuf->getHandle();
    DRW_DBG("\nCLAYER: "); DRW_DBGHL(CLAYER.code, CLAYER.size, CLAYER.ref);
    clayerHandle = CLAYER.ref;
    dwgHandle TEXTSTYLE = hBbuf->getHandle();
    DRW_DBG("\nTEXTSTYLE: "); DRW_DBGHL(TEXTSTYLE.code, TEXTSTYLE.size, TEXTSTYLE.ref);
    dwgHandle CELTYPE = hBbuf->getHandle();
    DRW_DBG("\nCELTYPE: "); DRW_DBGHL(CELTYPE.code, CELTYPE.size, CELTYPE.ref);
    if (version > DRW::AC1018) {//2007+
        dwgHandle CMATERIAL = hBbuf->getHandle();
        DRW_DBG("\nCMATERIAL: "); DRW_DBGHL(CMATERIAL.code, CMATERIAL.size, CMATERIAL.ref);
    }
    dwgHandle DIMSTYLE = hBbuf->getHandle();
    DRW_DBG("\nDIMSTYLE: "); DRW_DBGHL(DIMSTYLE.code, DIMSTYLE.size, DIMSTYLE.ref);
    dwgHandle CMLSTYLE = hBbuf->getHandle();
    DRW_DBG("\nCMLSTYLE: "); DRW_DBGHL(CMLSTYLE.code, CMLSTYLE.size, CMLSTYLE.ref);
    if (version > DRW::AC1014) {//2000+
        storeVar("PSVPSCALE", new DRW_Variant(40, buf->getBitDouble()));
    }
    storeVar("PINSBASE", new DRW_Variant(10, buf->get3BitDouble()));
    storeVar("PEXTMIN", new DRW_Variant(10, buf->get3BitDouble()));
    storeVar("PEXTMAX", new DRW_Variant(10, buf->get3BitDouble()));
    storeVar("PLIMMIN", new DRW_Variant(10, buf->get2RawDouble()));
    storeVar("PLIMMAX", new DRW_Variant(10, buf->get2RawDouble()));
    storeVar("PELEVATION", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("PUCSORG", new DRW_Variant(10, buf->get3BitDouble()));
    storeVar("PUCSXDIR", new DRW_Variant(10, buf->get3BitDouble()));
    storeVar("PUCSYDIR", new DRW_Variant(10, buf->get3BitDouble()));
    dwgHandle PUCSNAME = hBbuf->getHandle();
    DRW_DBG("\nPUCSNAME: "); DRW_DBGHL(PUCSNAME.code, PUCSNAME.size, PUCSNAME.ref);
    if (version > DRW::AC1014) {//2000+
        dwgHandle PUCSORTHOREF = hBbuf->getHandle();
        DRW_DBG("\nPUCSORTHOREF: "); DRW_DBGHL(PUCSORTHOREF.code, PUCSORTHOREF.size, PUCSORTHOREF.ref);
        storeVar("PUCSORTHOVIEW", new DRW_Variant(70, buf->getBitShort()));
        dwgHandle PUCSBASE = hBbuf->getHandle();
        DRW_DBG("\nPUCSBASE: "); DRW_DBGHL(PUCSBASE.code, PUCSBASE.size, PUCSBASE.ref);
        storeVar("PUCSORGTOP", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("PUCSORGBOTTOM", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("PUCSORGLEFT", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("PUCSORGRIGHT", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("PUCSORGFRONT", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("PUCSORGBACK", new DRW_Variant(10, buf->get3BitDouble()));
    }
    storeVar("INSBASE", new DRW_Variant(10, buf->get3BitDouble()));
    storeVar("EXTMIN", new DRW_Variant(10, buf->get3BitDouble()));
    storeVar("EXTMAX", new DRW_Variant(10, buf->get3BitDouble()));

    storeVar("LIMMIN", new DRW_Variant(10, buf->get2RawDouble()));
    storeVar("LIMMAX", new DRW_Variant(10, buf->get2RawDouble()));
    storeVar("ELEVATION", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("UCSORG", new DRW_Variant(10, buf->get3BitDouble()));
    storeVar("UCSXDIR", new DRW_Variant(10, buf->get3BitDouble()));
    storeVar("UCSYDIR", new DRW_Variant(10, buf->get3BitDouble()));
    dwgHandle UCSNAME = hBbuf->getHandle();
    DRW_DBG("\nUCSNAME: "); DRW_DBGHL(UCSNAME.code, UCSNAME.size, UCSNAME.ref);
    if (version > DRW::AC1014) {//2000+
        dwgHandle UCSORTHOREF = hBbuf->getHandle();
        DRW_DBG("\nUCSORTHOREF: "); DRW_DBGHL(UCSORTHOREF.code, UCSORTHOREF.size, UCSORTHOREF.ref);
        storeVar("UCSORTHOVIEW", new DRW_Variant(70, buf->getBitShort()));
        dwgHandle UCSBASE = hBbuf->getHandle();
        DRW_DBG("\nUCSBASE: "); DRW_DBGHL(UCSBASE.code, UCSBASE.size, UCSBASE.ref);
        storeVar("UCSORGTOP", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("UCSORGBOTTOM", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("UCSORGLEFT", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("UCSORGRIGHT", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("UCSORGFRONT", new DRW_Variant(10, buf->get3BitDouble()));
        storeVar("UCSORGBACK", new DRW_Variant(10, buf->get3BitDouble()));
        if (version < DRW::AC1021) {//2004-
            storeVar("DIMPOST", new DRW_Variant(1, buf->getCP8Text()));
            storeVar("DIMAPOST", new DRW_Variant(1, buf->getCP8Text()));
        }
    }
    if (version < DRW::AC1015) {//r14-
        storeVar("DIMTOL", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMLIM", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTIH", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTOH", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSE1", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSE2", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMALT", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTOFL", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSAH", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTIX", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSOXD", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMALTD", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DIMZIN", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DIMSD1", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSD2", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTOLJ", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DIMJUST", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DIMFIT", new DRW_Variant(70, buf->getRawChar8()));///////////
        storeVar("DIMUPT", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTZIN", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DIMALTZ", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DIMALTTZ", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DIMTAD", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DIMUNIT", new DRW_Variant(70, buf->getBitShort()));///////////
        storeVar("DIMAUNIT", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMDEC", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMTDEC", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMALTU", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMALTTD", new DRW_Variant(70, buf->getBitShort()));
        dwgHandle DIMTXSTY = hBbuf->getHandle();
        DRW_DBG("\nDIMTXSTY: "); DRW_DBGHL(DIMTXSTY.code, DIMTXSTY.size, DIMTXSTY.ref);
    }
    storeVar("DIMSCALE", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMASZ", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMEXO", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMDLI", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMEXE", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMRND", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMDLE", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMTP", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMTM", new DRW_Variant(40, buf->getBitDouble()));
    if (version > DRW::AC1018) {//2007+
        storeVar("DIMFXL", new DRW_Variant(40, buf->getBitDouble()));//////////////////
        storeVar("DIMJOGANG", new DRW_Variant(40, buf->getBitDouble()));///////////////
        storeVar("DIMTFILL", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMTFILLCLR", new DRW_Variant(62, buf->getCmColor(version)));
    }
    if (version > DRW::AC1014) {//2000+
        storeVar("DIMTOL", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMLIM", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTIH", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTOH", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSE1", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSE2", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTAD", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMZIN", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMAZIN", new DRW_Variant(70, buf->getBitShort()));
    }
    if (version > DRW::AC1018) {//2007+
        storeVar("DIMARCSYM", new DRW_Variant(70, buf->getBitShort()));
    }
    storeVar("DIMTXT", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMCEN", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMTSZ", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMALTF", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMLFAC", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMTVP", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMTFAC", new DRW_Variant(40, buf->getBitDouble()));
    storeVar("DIMGAP", new DRW_Variant(40, buf->getBitDouble()));
    if (version < DRW::AC1015) {//r14-
        storeVar("DIMPOST", new DRW_Variant(1, buf->getCP8Text()));
        storeVar("DIMAPOST", new DRW_Variant(1, buf->getCP8Text()));
        storeVar("DIMBLK", new DRW_Variant(1, buf->getCP8Text()));
        storeVar("DIMBLK1", new DRW_Variant(1, buf->getCP8Text()));
        storeVar("DIMBLK2", new DRW_Variant(1, buf->getCP8Text()));
    }
    if (version > DRW::AC1014) {//2000+
        storeVar("DIMALTRND", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("DIMALT", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMALTD", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMTOFL", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSAH", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTIX", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSOXD", new DRW_Variant(70, buf->getBit()));
    }
    storeVar("DIMCLRD", new DRW_Variant(70, buf->getCmColor(version)));//RLZ: TODO read CMC or EMC color
    storeVar("DIMCLRE", new DRW_Variant(70, buf->getCmColor(version)));//RLZ: TODO read CMC or EMC color
    storeVar("DIMCLRT", new DRW_Variant(70, buf->getCmColor(version)));//RLZ: TODO read CMC or EMC color
    if (version > DRW::AC1014) {//2000+
        storeVar("DIMADEC", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMDEC", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMTDEC", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMALTU", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMALTTD", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMAUNIT", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMFRAC", new DRW_Variant(70, buf->getBitShort()));// DIMFRAC (fraction format)
        storeVar("DIMLUNIT", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMDSEP", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMTMOVE", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMJUST", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMSD1", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMSD2", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMTOLJ", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMTZIN", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMALTZ", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMALTTZ", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMUPT", new DRW_Variant(70, buf->getBit()));
        storeVar("DIMATFIT", new DRW_Variant(70, buf->getBitShort()));
    }
    if (version > DRW::AC1018) {//2007+
        storeVar("DIMFXLON", new DRW_Variant(70, buf->getBit()));////////////////
    }
    if (version > DRW::AC1021) {//2010+
        storeVar("DIMTXTDIRECTION", new DRW_Variant(70, buf->getBit()));////////////////
        storeVar("DIMALTMZF", new DRW_Variant(40, buf->getBitDouble()));////////////////
        storeVar("DIMMZF", new DRW_Variant(40, buf->getBitDouble()));////////////////
    }
    if (version > DRW::AC1014) {//2000+
        dwgHandle DIMTXSTY = hBbuf->getHandle();
        DRW_DBG("\nDIMTXSTY: "); DRW_DBGHL(DIMTXSTY.code, DIMTXSTY.size, DIMTXSTY.ref);
        dwgHandle DIMLDRBLK = hBbuf->getHandle();
        DRW_DBG("\nDIMLDRBLK: "); DRW_DBGHL(DIMLDRBLK.code, DIMLDRBLK.size, DIMLDRBLK.ref);
        dwgHandle DIMBLK = hBbuf->getHandle();
        DRW_DBG("\nDIMBLK: "); DRW_DBGHL(DIMBLK.code, DIMBLK.size, DIMBLK.ref);
        dwgHandle DIMBLK1 = hBbuf->getHandle();
        DRW_DBG("\nDIMBLK1: "); DRW_DBGHL(DIMBLK1.code, DIMBLK1.size, DIMBLK1.ref);
        dwgHandle DIMBLK2 = hBbuf->getHandle();
        DRW_DBG("\nDIMBLK2: "); DRW_DBGHL(DIMBLK2.code, DIMBLK2.size, DIMBLK2.ref);
    }
    if (version > DRW::AC1018) {//2007+
        dwgHandle DIMLTYPE = hBbuf->getHandle();
        DRW_DBG("\nDIMLTYPE: "); DRW_DBGHL(DIMLTYPE.code, DIMLTYPE.size, DIMLTYPE.ref);
        dwgHandle DIMLTEX1 = hBbuf->getHandle();
        DRW_DBG("\nDIMLTEX1: "); DRW_DBGHL(DIMLTEX1.code, DIMLTEX1.size, DIMLTEX1.ref);
        dwgHandle DIMLTEX2 = hBbuf->getHandle();
        DRW_DBG("\nDIMLTEX2: "); DRW_DBGHL(DIMLTEX2.code, DIMLTEX2.size, DIMLTEX2.ref);
    }
    if (version > DRW::AC1014) {//2000+
        storeVar("DIMLWD", new DRW_Variant(70, buf->getBitShort()));
        storeVar("DIMLWE", new DRW_Variant(70, buf->getBitShort()));
    }
    dwgHandle CONTROL = hBbuf->getHandle();
    DRW_DBG("\nBLOCK CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    blockCtrl = CONTROL.ref;
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nLAYER CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    layerCtrl = CONTROL.ref;
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nSTYLE CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    styleCtrl = CONTROL.ref;
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nLINETYPE CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    linetypeCtrl = CONTROL.ref;
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nVIEW CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    viewCtrl = CONTROL.ref;
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nUCS CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    ucsCtrl = CONTROL.ref;
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nVPORT CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    vportCtrl = CONTROL.ref;
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nAPPID CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    appidCtrl = CONTROL.ref;
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nDIMSTYLE CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    dimstyleCtrl = CONTROL.ref;
    if (version < DRW::AC1018) {//r2000-
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nVIEWPORT ENTITY HEADER CONTROL: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
        vpEntHeaderCtrl = CONTROL.ref; //RLZ: only in R13-R15 ????
    }
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nDICT ACAD_GROUP: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nDICT ACAD_MLINESTYLE: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nDICT NAMED OBJS: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);

    if (version > DRW::AC1014) {//2000+
        storeVar("TSTACKALIGN", new DRW_Variant(70, buf->getBitShort()));
        storeVar("TSTACKSIZE", new DRW_Variant(70, buf->getBitShort()));
        if (version < DRW::AC1021) {//2004-
            storeVar("HYPERLINKBASE", new DRW_Variant(1, buf->getCP8Text()));
            storeVar("STYLESHEET", new DRW_Variant(1, buf->getCP8Text()));
        }
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nDICT LAYOUTS: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nDICT PLOTSETTINGS: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nDICT PLOTSTYLES: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    }
    if (version > DRW::AC1015) {//2004+
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nDICT MATERIALS: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nDICT COLORS: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    }
    if (version > DRW::AC1018) {//2007+
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nDICT VISUALSTYLE: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    }
    if (version > DRW::AC1024) {//2013+
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nUNKNOWN HANDLE: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    }
    if (version > DRW::AC1014) {//2000+
        dwgFlags = buf->getBitLong();
        DRW_DBG("\nFlags: "); DRW_DBGH(dwgFlags);
        storeVar("EXTNAMES", new DRW_Variant(290, (dwgFlags & ExtendedNames) != 0 ? 1 : 0));
        storeVar("INSUNITS", new DRW_Variant(70, buf->getBitShort()));
        std::uint16_t cepsntype = buf->getBitShort();
        storeVar("CEPSNTYPE", new DRW_Variant(70, cepsntype));
        if (cepsntype == 3){
            CONTROL = hBbuf->getHandle();
            DRW_DBG("\nCPSNID HANDLE: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
        }
        if (version < DRW::AC1021) {//2004-
            storeVar("FINGERPRINTGUID", new DRW_Variant(1, buf->getCP8Text()));
            storeVar("VERSIONGUID", new DRW_Variant(1, buf->getCP8Text()));
        }
    }
    if (version > DRW::AC1015) {//2004+
        storeVar("SORTENTS", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("INDEXCTL", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("HIDETEXT", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("XCLIPFRAME", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DIMASSOC", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("HALOGAP", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("OBSCUREDCOLOR", new DRW_Variant(70, buf->getBitShort()));
        storeVar("INTERSECTIONCOLOR", new DRW_Variant(70, buf->getBitShort()));
        storeVar("OBSCUREDLTYPE", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("INTERSECTIONDISPLAY", new DRW_Variant(70, buf->getRawChar8()));
        if (version < DRW::AC1021) {//2004-
            storeVar("PROJECTNAME", new DRW_Variant(1, buf->getCP8Text()));
        }
    }
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nBLOCK PAPER_SPACE: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nBLOCK MODEL_SPACE: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nLTYPE BYLAYER: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nLTYPE BYBLOCK: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    CONTROL = hBbuf->getHandle();
    DRW_DBG("\nLTYPE CONTINUOUS: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
    if (version > DRW::AC1018) {//2007+
        storeVar("CAMERADISPLAY", new DRW_Variant(70, buf->getBit()));
        DRW_DBG("\nUnknown 2007+ long1: "); DRW_DBG(buf->getBitLong());
        DRW_DBG("\nUnknown 2007+ long2: "); DRW_DBG(buf->getBitLong());
        DRW_DBG("\nUnknown 2007+ double2: "); DRW_DBG(buf->getBitDouble());
        storeVar("STEPSPERSEC", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("STEPSIZE", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("3DDWFPREC", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("LENSLENGTH", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("CAMERAHEIGHT", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("SOLIDHIST", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("SHOWHIST", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("PSOLWIDTH", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("PSOLHEIGHT", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("LOFTANG1", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("LOFTANG2", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("LOFTMAG1", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("LOFTMAG2", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("LOFTPARAM", new DRW_Variant(70, buf->getBitShort()));
        storeVar("LOFTNORMALS", new DRW_Variant(40, buf->getRawChar8()));
        storeVar("LATITUDE", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("LONGITUDE", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("NORTHDIRECTION", new DRW_Variant(40, buf->getBitDouble()));
        storeVar("TIMEZONE", new DRW_Variant(70, buf->getBitLong()));
        storeVar("LIGHTGLYPHDISPLAY", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("TILEMODELIGHTSYNCH", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DWFFRAME", new DRW_Variant(70, buf->getRawChar8()));
        storeVar("DGNFRAME", new DRW_Variant(70, buf->getRawChar8()));
        DRW_DBG("\nUnknown 2007+ BIT: "); DRW_DBG(buf->getBit());
        storeVar("INTERFERECOLOR", new DRW_Variant(70, buf->getCmColor(version)));
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nINTERFEREOBJVS: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nINTERFEREVPVS: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
        CONTROL = hBbuf->getHandle();
        DRW_DBG("\nDRAGVS: "); DRW_DBGHL(CONTROL.code, CONTROL.size, CONTROL.ref);
        storeVar("CSHADOW", new DRW_Variant(70, buf->getRawChar8()));
        DRW_DBG("\nUnknown 2007+ double2: "); DRW_DBG(buf->getBitDouble());
    }
    if (version > DRW::AC1012) {//R14+
        DRW_DBG("\nUnknown R14+ short1: "); DRW_DBG(buf->getBitShort());
        DRW_DBG("\nUnknown R14+ short2: "); DRW_DBG(buf->getBitShort());
        DRW_DBG("\nUnknown R14+ short3: "); DRW_DBG(buf->getBitShort());
        DRW_DBG("\nUnknown R14+ short4: "); DRW_DBG(buf->getBitShort());
    }

    DRW_DBG("\nbuf position: "); DRW_DBG(buf->getPosition());
    DRW_DBG("  buf bit position: "); DRW_DBG(buf->getBitPos());


    /**** RLZ: disabled, pending to read all data ***/
    //Start reading string stream for 2007 and further
    if (version > DRW::AC1018) {//2007+
        if (!buf->seekR2007StringStream(endBitPos))
            return false;
        DRW_DBG("\nstring buf position: "); DRW_DBG(buf->getPosition());
        DRW_DBG("\nstring buf bit position: "); DRW_DBG(buf->getBitPos());
        DRW_DBG("\nUnknown text1: "); DRW_DBG(buf->getUCSText(false));
        DRW_DBG("\nUnknown text2: "); DRW_DBG(buf->getUCSText(false));
        DRW_DBG("\nUnknown text3: "); DRW_DBG(buf->getUCSText(false));
        DRW_DBG("\nUnknown text4: "); DRW_DBG(buf->getUCSText(false));
        storeVar("MENU", new DRW_Variant(1, buf->getUCSText(false)));
        storeVar("DIMPOST", new DRW_Variant(1, buf->getUCSText(false)));
        storeVar("DIMAPOST", new DRW_Variant(1, buf->getUCSText(false)));
        if (version > DRW::AC1021) {//2010+
            storeVar("DIMALTMZS", new DRW_Variant(70, buf->getUCSText(false)));//RLZ: pending to verify//////////////
            storeVar("DIMMZS", new DRW_Variant(70, buf->getUCSText(false)));//RLZ: pending to verify//////////////
        }
        storeVar("HYPERLINKBASE", new DRW_Variant(1, buf->getUCSText(false)));
        storeVar("STYLESHEET", new DRW_Variant(1, buf->getUCSText(false)));
        storeVar("FINGERPRINTGUID", new DRW_Variant(1, buf->getUCSText(false)));
        DRW_DBG("\nstring buf position: "); DRW_DBG(buf->getPosition());
        DRW_DBG("  string buf bit position: "); DRW_DBG(buf->getBitPos());
        storeVar("VERSIONGUID", new DRW_Variant(1, buf->getUCSText(false)));
        DRW_DBG("\nstring buf position: "); DRW_DBG(buf->getPosition());
        DRW_DBG("  string buf bit position: "); DRW_DBG(buf->getBitPos());
        storeVar("PROJECTNAME", new DRW_Variant(1, buf->getUCSText(false)));
    }
/***    ****/
    DRW_DBG("\nstring buf position: "); DRW_DBG(buf->getPosition());
    DRW_DBG("  string buf bit position: "); DRW_DBG(buf->getBitPos());

    // Header encode/decode unit tests and a few embedders pass the compact
    // standalone form: an RL size followed by exactly that many body bytes,
    // without the section's begin/end sentinels and CRC. Keep that form
    // bounded and skip only the trailer reads; real DWG section buffers start
    // after the 16-byte begin sentinel and still require the complete trailer.
    const bool standaloneBody = headerStart == 0
        && buf->size() >= sizeof(std::uint32_t)
        && size == buf->size() - sizeof(std::uint32_t);
    if (standaloneBody) {
        std::uint64_t cursorBit = 0;
        std::uint64_t bufferBits = 0;
        if (!dwgSafety::multiply(buf->getPosition(), 8, cursorBit)
            || !dwgSafety::add(cursorBit, buf->getBitPos(), cursorBit)
            || !dwgSafety::multiply(buf->size(), 8, bufferBits)
            || cursorBit > bufferBits)
            return false;
        return result;
    }

    if (DRW_DBGGL == DRW_dbg::Level::Debug){
        for (auto it=vars.begin(); it!=vars.end(); ++it){
            DRW_DBG("\n"); DRW_DBG(it->first); DRW_DBG(": ");
            switch (it->second->type()){
            case DRW_Variant::INTEGER:
                DRW_DBG(it->second->content.i);
                break;
            case DRW_Variant::DOUBLE:
                DRW_DBG(it->second->content.d);
                break;
            case DRW_Variant::STRING:
                DRW_DBG(it->second->content.s->c_str());
                break;
            case DRW_Variant::COORD:
                 DRW_DBG("x= "); DRW_DBG(it->second->content.v->x);
                 DRW_DBG(", y= "); DRW_DBG(it->second->content.v->y);
                 DRW_DBG(", z= "); DRW_DBG(it->second->content.v->z);
                break;
            default:
                break;
            }
             DRW_DBG(" code: ");DRW_DBG(it->second->code());
        }
    }

    // The section RL includes every field after the RL itself, including the
    // optional R2010+/R2018 high-size field.  Therefore its CRC is always at
    // the end of the declared payload; do not skip hSize a second time.
    buf->setPosition(size + 16 + 4);
    DRW_DBG("\nsetting position to: "); DRW_DBG(buf->getPosition());
    DRW_DBG("\nHeader CRC: "); DRW_DBGH(buf->getRawShort16());
    DRW_DBG("\nbuf position: "); DRW_DBG(buf->getPosition());
    DRW_DBG("\ndwg header end sentinel= ");
    for (int i=0; i<16;i++) {
        DRW_DBGH(buf->getRawChar8()); DRW_DBG(" ");
    }

    //temporary code to show header end sentinel
    std::uint64_t sz= buf->size()-1;
    if (version < DRW::AC1018) {//pre 2004
        sz= buf->size()-16;
        buf->setPosition(sz);
        DRW_DBG("\nsetting position to: "); DRW_DBG(buf->getPosition());
        DRW_DBG("\ndwg header end sentinel= ");
        for (int i=0; i<16;i++) {
            DRW_DBGH(buf->getRawChar8()); DRW_DBG(" ");
        }
    } else if (version == DRW::AC1018) {//2004
//        sz= buf->size()-132;
//        buf->setPosition(sz);
        buf->moveBitPos(-128);
        DRW_DBG("\nsetting position to: "); DRW_DBG(buf->getPosition());
        DRW_DBG("\ndwg header end sentinel= ");
        for (int i=0; i<16;i++) {
            DRW_DBGH(buf->getRawChar8()); DRW_DBG(" ");
        }
    } else if (version == DRW::AC1021) {//2007
        sz= buf->size()-16;
        buf->setPosition(sz);
        DRW_DBG("\nsetting position to: "); DRW_DBG(buf->getPosition());
        DRW_DBG("\ndwg header end sentinel= ");
        for (int i=0; i<16;i++) {
            DRW_DBGH(buf->getRawChar8()); DRW_DBG(" ");
        }
    } else if (version == DRW::AC1024) {//2010
//        sz= buf->size()-93;
//        buf->setPosition(sz);
        buf->moveBitPos(-128);
        DRW_DBG("\nsetting position to: "); DRW_DBG(buf->getPosition());
        DRW_DBG("\ndwg header end sentinel= ");
        for (int i=0; i<16;i++) {
            DRW_DBGH(buf->getRawChar8()); DRW_DBG(" ");
        }
    } else if (version == DRW::AC1027 || version == DRW::AC1032) {//2013+
//        sz= buf->size()-76;
//        buf->setPosition(sz);
        buf->moveBitPos(-128);
        DRW_DBG("\nsetting position to: "); DRW_DBG(buf->getPosition());
        DRW_DBG("\ndwg header end sentinel= ");
        for (int i=0; i<16;i++) {
            DRW_DBGH(buf->getRawChar8()); DRW_DBG(" ");
        }
    }

    return result;
}

// ---------------------------------------------------------------------------
// DRW_Header::encodeDwg — Phase 3a (drafted 2026-05-14)
// ---------------------------------------------------------------------------
// Inverse of parseDwg.  Emits the bit-packed HEADER section body for R2000
// (AC1015).  The caller (dwgWriter15::writeDwgHeader) has already emitted
// the 16-byte begin sentinel + 4-byte RL section-size placeholder; this
// function appends the variable stream starting right after them.  The
// caller appends the 16-byte end sentinel + 2-byte CRC16 LE after we return
// and back-patches the size placeholder.
//
// For R2000 the handle stream is INLINE with the data stream — buf and
// hBbuf are the same accumulator.  Future versions will diverge.
//
// Order of emission must match parseDwg EXACTLY.  See deep-review notes
// in /Users/dli/.claude/plans/dwg-write-phase3-tables-objects.md for the
// 13-handle control-handle block and the conditional layout.

namespace {
    /// Look up a header var tolerant of either naming convention.
    /// DWG-side parseDwg stores bare keys ("LUPREC"); DXF-side parseCode and
    /// the app's writeHeader push $-prefixed keys ("$LUPREC").  This helper
    /// tries the caller-supplied key first (preserving bare-on-both DWG
    /// round-trip semantics), then falls back to the alternate form so the
    /// DXF -> DWG export path (where vars were filled with $NAME keys) finds
    /// the values instead of emitting encoder defaults.  Centralizing the
    /// fallback here keeps the DXF reader/writer surfaces untouched.
    auto findVar(const DRW_Header& hdr, const std::string& name) {
        auto it = hdr.vars.find(name);
        if (it != hdr.vars.end()) return it;
        if (!name.empty() && name.front() == '$') {
            return hdr.vars.find(name.substr(1));
        }
        return hdr.vars.find(std::string{"$"} + name);
    }
    /// Look up a 1-bit boolean var in DRW_Header::vars; default 0.
    std::uint8_t boolVar(const DRW_Header& hdr, const std::string& name) {
        auto it = findVar(hdr, name);
        if (it == hdr.vars.end() || !it->second) return 0;
        return static_cast<std::uint8_t>(it->second->i_val() & 1);
    }
    /// Look up a BS/BL int var; default 0 (or caller-supplied default).
    std::int32_t intVar(const DRW_Header& hdr, const std::string& name, std::int32_t def = 0) {
        auto it = findVar(hdr, name);
        if (it == hdr.vars.end() || !it->second) return def;
        return it->second->i_val();
    }
    /// Look up a BD float var; default 0.0 (or caller-supplied).
    double dblVar(const DRW_Header& hdr, const std::string& name, double def = 0.0) {
        auto it = findVar(hdr, name);
        if (it == hdr.vars.end() || !it->second) return def;
        return it->second->d_val();
    }
    /// Look up a 3BD coord var; default {0,0,0}.
    DRW_Coord coordVar(const DRW_Header& hdr, const std::string& name) {
        auto it = findVar(hdr, name);
        if (it == hdr.vars.end() || !it->second
            || it->second->type() != DRW_Variant::COORD
            || it->second->coord() == nullptr) {
            return {0.0, 0.0, 0.0};
        }
        return *it->second->coord();
    }
    /// Look up a TV string var; default empty.
    UTF8STRING strVar(const DRW_Header& hdr, const std::string& name) {
        auto it = findVar(hdr, name);
        if (it == hdr.vars.end() || !it->second
            || it->second->type() != DRW_Variant::STRING) {
            return {};
        }
        return UTF8STRING(it->second->c_str());
    }
    /// Build an absolute hard-pointer handle (code 5), including null refs.
    dwgHandle makeHardPtr(std::uint32_t ref) {
        dwgHandle h;
        h.code = 5;
        h.ref  = ref;
        h.size = 0;
        if (ref != 0) {
            std::uint32_t t = ref;
            while (t != 0) { t >>= 8; ++h.size; }
        }
        return h;
    }
    /// Build a hard-owner handle (code 3) for the HEADER's root records.
    dwgHandle makeHardOwner(std::uint32_t ref) {
        dwgHandle h;
        h.code = 3;
        h.ref  = ref;
        h.size = 0;
        if (ref != 0) {
            std::uint32_t t = ref;
            while (t != 0) { t >>= 8; ++h.size; }
        }
        return h;
    }
    /// Decompose a stored TDCREATE-style double `julianDay + msec/86_400_000`
    /// back into the two BLs encodeDwg writes.  Inverse of:
    ///   day = getBitLong(); msec = getBitLong();
    ///   stored = day + msec/86_400_000.0;
    /// For an empty header (stored == 0.0) the result is (0, 0).  Round to the
    /// nearest millisecond to absorb the FP error introduced by the division.
    void splitTimeVar(double stored, std::int32_t& day, std::int32_t& msecOut) {
        constexpr double kMsecPerDay = 86400000.0;
        const double dayFloor = std::floor(stored);
        day = static_cast<std::int32_t>(dayFloor);
        const double frac = stored - dayFloor;
        msecOut = static_cast<std::int32_t>(std::lround(frac * kMsecPerDay));
        // A msec of exactly 86_400_000 occurs if `frac` is essentially 1 due
        // to FP rounding; carry to the next day.
        if (msecOut >= static_cast<std::int32_t>(kMsecPerDay)) {
            day += 1;
            msecOut = 0;
        }
    }
} // namespace

bool DRW_Header::encodeDwg(DRW::Version version, dwgBufferW *buf, dwgBufferW *hBbuf,
                           dwgBufferW *strBuf) {
    const std::uint32_t encodeStartBit = buf->bitCount();
    m_dwgHandseedBitOffset = kInvalidDwgHandseedBitOffset;
    if (version != DRW::AC1015 && version != DRW::AC1018 &&
        version != DRW::AC1021 && version != DRW::AC1024 &&
        version != DRW::AC1027 &&
        version != DRW::AC1032) return false;

    // -------- REQUIREDVERSIONS (parseDwg:1786-1789) -------------------------
    if (version > DRW::AC1024) {
        buf->putBitLongLong(0);  // REQUIREDVERSIONS (AC1027+)
    }

    // -------- Unknown 4 BDs (parseDwg:1789-1792) ----------------------------
    buf->putBitDouble(0.0);
    buf->putBitDouble(0.0);
    buf->putBitDouble(0.0);
    buf->putBitDouble(0.0);

    // -------- 4 CP8 string unknowns (parseDwg:1793-1798) --------------------
    // Gated on `version < AC1021` (2007-).  R2000/R2004 hits this branch.
    if (version < DRW::AC1021) {
        buf->putCP8Text(std::string());
        buf->putCP8Text(std::string());
        buf->putCP8Text(std::string());
        buf->putCP8Text(std::string());
    }

    // -------- Unknown longs (parseDwg:1799-1800) ----------------------------
    // parseDwg comments call these "Unknown long1 (24L)" and "(0L)".  Real
    // R2000 files have 24 and 0 respectively.
    buf->putBitLong(24);
    buf->putBitLong(0);

    // -------- Current-view handle (parseDwg:1804-1807) ----------------------
    // R2000 and earlier only (parseDwg skips this for AC1018+).
    if (version < DRW::AC1018) {
        hBbuf->putHandle(makeHardPtr(0));
    }

    // -------- 9 single-bit vars (parseDwg:1808-1819; R2000-relevant set) ----
    buf->putBit(boolVar(*this, "DIMASO"));
    buf->putBit(boolVar(*this, "DIMSHO"));
    buf->putBit(boolVar(*this, "PLINEGEN"));
    buf->putBit(boolVar(*this, "ORTHOMODE"));
    buf->putBit(boolVar(*this, "REGENMODE"));
    buf->putBit(boolVar(*this, "FILLMODE"));
    buf->putBit(boolVar(*this, "QTEXTMODE"));
    buf->putBit(boolVar(*this, "PSLTSCALE"));
    buf->putBit(boolVar(*this, "LIMCHECK"));
    if (version > DRW::AC1015) {   // R2004+: undocumented bit (parseDwg:1824-1826)
        buf->putBit(0);
    }

    // -------- 11 more single-bit vars (parseDwg:1827-1847) ------------------
    buf->putBit(boolVar(*this, "USRTIMER"));
    buf->putBit(boolVar(*this, "SKPOLY"));
    buf->putBit(boolVar(*this, "ANGDIR"));
    buf->putBit(boolVar(*this, "SPLFRAME"));
    buf->putBit(boolVar(*this, "MIRRTEXT"));
    buf->putBit(boolVar(*this, "WORLDVIEW"));
    buf->putBit(boolVar(*this, "TILEMODE"));
    buf->putBit(boolVar(*this, "PLIMCHECK"));
    buf->putBit(boolVar(*this, "VISRETAIN"));
    buf->putBit(boolVar(*this, "DISPSILH"));
    buf->putBit(boolVar(*this, "PELLIPSE"));

    // -------- PROXIGRAPHICS through PDMODE (parseDwg:1845-1861) -------------
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "PROXIGRAPHICS", 1)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "TREEDEPTH", 3020)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "LUNITS", 2)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "LUPREC", 4)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "AUNITS", 0)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "AUPREC", 0)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "ATTMODE", 1)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "PDMODE", 0)));
    if (version > DRW::AC1015) {  // R2004+: 3 unknown BLs (parseDwg:1868-1872)
        buf->putBitLong(0);
        buf->putBitLong(0);
        buf->putBitLong(0);
    }

    // -------- USERI1..5 + spline/surface family (parseDwg:1873-1888) --------
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "USERI1")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "USERI2")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "USERI3")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "USERI4")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "USERI5")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "SPLINESEGS", 8)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "SURFU", 6)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "SURFV", 6)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "SURFTYPE", 6)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "SURFTAB1", 6)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "SURFTAB2", 6)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "SPLINETYPE", 6)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "SHADEDGE", 3)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "SHADEDIF", 70)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "UNITMODE")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "MAXACTVP", 64)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "ISOLINES", 4)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "CMLJUST")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "TEXTQLTY", 50)));

    // -------- LTSCALE through CELTSCALE (parseDwg:1889-1909) ----------------
    buf->putBitDouble(dblVar(*this, "LTSCALE", 1.0));
    buf->putBitDouble(dblVar(*this, "TEXTSIZE", 2.5));
    buf->putBitDouble(dblVar(*this, "TRACEWID", 1.0));
    buf->putBitDouble(dblVar(*this, "SKETCHINC", 1.0));
    buf->putBitDouble(dblVar(*this, "FILLETRAD", 0.0));
    buf->putBitDouble(dblVar(*this, "THICKNESS", 0.0));
    buf->putBitDouble(dblVar(*this, "ANGBASE", 0.0));
    buf->putBitDouble(dblVar(*this, "PDSIZE", 0.0));
    buf->putBitDouble(dblVar(*this, "PLINEWID", 0.0));
    buf->putBitDouble(dblVar(*this, "USERR1", 0.0));
    buf->putBitDouble(dblVar(*this, "USERR2", 0.0));
    buf->putBitDouble(dblVar(*this, "USERR3", 0.0));
    buf->putBitDouble(dblVar(*this, "USERR4", 0.0));
    buf->putBitDouble(dblVar(*this, "USERR5", 0.0));
    buf->putBitDouble(dblVar(*this, "CHAMFERA", 0.0));
    buf->putBitDouble(dblVar(*this, "CHAMFERB", 0.0));
    buf->putBitDouble(dblVar(*this, "CHAMFERC", 0.0));
    buf->putBitDouble(dblVar(*this, "CHAMFERD", 0.0));
    buf->putBitDouble(dblVar(*this, "FACETRES", 0.5));
    buf->putBitDouble(dblVar(*this, "CMLSCALE", 1.0));
    buf->putBitDouble(dblVar(*this, "CELTSCALE", 1.0));

    // -------- MENU string (gated version < AC1021) --------------------------
    if (version < DRW::AC1021) {
        buf->putCP8Text(strVar(*this, "MENU"));
    }

    // -------- TDCREATE / TDUPDATE / TDINDWG / TDUSRTIMER (4 pairs of BLs) ---
    {
        std::int32_t day, msec;
        splitTimeVar(dblVar(*this, "TDCREATE"), day, msec);
        buf->putBitLong(day);
        buf->putBitLong(msec);
    }
    {
        std::int32_t day, msec;
        splitTimeVar(dblVar(*this, "TDUPDATE"), day, msec);
        buf->putBitLong(day);
        buf->putBitLong(msec);
    }
    if (version > DRW::AC1015) {  // R2004+: 3 unknown BLs (parseDwg:1931-1935)
        buf->putBitLong(0);
        buf->putBitLong(0);
        buf->putBitLong(0);
    }
    {
        std::int32_t day, msec;
        splitTimeVar(dblVar(*this, "TDINDWG"), day, msec);
        buf->putBitLong(day);
        buf->putBitLong(msec);
    }
    {
        std::int32_t day, msec;
        splitTimeVar(dblVar(*this, "TDUSRTIMER"), day, msec);
        buf->putBitLong(day);
        buf->putBitLong(msec);
    }

    // -------- CECOLOR + first handle block (parseDwg:1947-1963) -------------
    buf->putCmColor(version, static_cast<std::uint16_t>(intVar(*this, "CECOLOR", 256)));
    // HANDSEED — emitted into the DATA stream (`buf`), not hBbuf.
    // Stored in DRW_Header::handSeed (set by parseDwg on read; settable
    // by the writer caller from the HandleAllocator's high-water mark
    // for fresh documents).  A zero value emits as a null handle —
    // libdxfrw round-trip tolerates it, but AutoCAD will refresh
    // HANDSEED to `max(handle)+1` on first save and mark the file
    // modified.  See Risk 4j.
    // Keep a fixed-width payload so the writer can patch HANDSEED after every
    // object has received a handle, without shifting later section offsets.
    m_dwgHandseedBitOffset = buf->bitCount() - encodeStartBit + 8;
    buf->putFixedHandle(0, static_cast<std::uint8_t>(sizeof(handSeed)), handSeed);
    // The following 5 handles emit to the HANDLE stream.  For R2000 the
    // handle stream is inline (buf == hBbuf in our usage).
    hBbuf->putHandle(makeHardPtr(clayerHandle != 0 ? clayerHandle
                                                   : DRW::DwgLayer0Handle));  // CLAYER
    hBbuf->putHandle(makeHardPtr(DRW::DwgStandardTextStyleHandle));  // TEXTSTYLE
    hBbuf->putHandle(makeHardPtr(DRW::DwgLtypeByLayerHandle));  // CELTYPE
    if (version > DRW::AC1018) {       // 2007+: CMATERIAL (parseDwg:1960-1963)
        hBbuf->putHandle(makeHardPtr(0));
    }
    hBbuf->putHandle(makeHardPtr(DRW::DwgStandardDimstyleHandle));  // DIMSTYLE
    hBbuf->putHandle(makeHardPtr(0));  // CMLSTYLE

    // -------- Paper-space view block (parseDwg:1965-1989) -------------------
    buf->putBitDouble(dblVar(*this, "PSVPSCALE", 1.0));
    buf->put3BitDouble(coordVar(*this, "PINSBASE"));
    buf->put3BitDouble(coordVar(*this, "PEXTMIN"));
    buf->put3BitDouble(coordVar(*this, "PEXTMAX"));
    buf->put2RawDouble(coordVar(*this, "PLIMMIN"));
    buf->put2RawDouble(coordVar(*this, "PLIMMAX"));
    buf->putBitDouble(dblVar(*this, "PELEVATION"));
    buf->put3BitDouble(coordVar(*this, "PUCSORG"));
    buf->put3BitDouble(coordVar(*this, "PUCSXDIR"));
    buf->put3BitDouble(coordVar(*this, "PUCSYDIR"));
    hBbuf->putHandle(makeHardPtr(0));  // PUCSNAME
    hBbuf->putHandle(makeHardPtr(0));  // PUCSORTHOREF
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "PUCSORTHOVIEW")));
    hBbuf->putHandle(makeHardPtr(0));  // PUCSBASE
    buf->put3BitDouble(coordVar(*this, "PUCSORGTOP"));
    buf->put3BitDouble(coordVar(*this, "PUCSORGBOTTOM"));
    buf->put3BitDouble(coordVar(*this, "PUCSORGLEFT"));
    buf->put3BitDouble(coordVar(*this, "PUCSORGRIGHT"));
    buf->put3BitDouble(coordVar(*this, "PUCSORGFRONT"));
    buf->put3BitDouble(coordVar(*this, "PUCSORGBACK"));

    // -------- Model-space view block (parseDwg:1991-2018) -------------------
    buf->put3BitDouble(coordVar(*this, "INSBASE"));
    buf->put3BitDouble(coordVar(*this, "EXTMIN"));
    buf->put3BitDouble(coordVar(*this, "EXTMAX"));
    buf->put2RawDouble(coordVar(*this, "LIMMIN"));
    buf->put2RawDouble(coordVar(*this, "LIMMAX"));
    buf->putBitDouble(dblVar(*this, "ELEVATION"));
    buf->put3BitDouble(coordVar(*this, "UCSORG"));
    buf->put3BitDouble(coordVar(*this, "UCSXDIR"));
    buf->put3BitDouble(coordVar(*this, "UCSYDIR"));
    hBbuf->putHandle(makeHardPtr(0));  // UCSNAME
    hBbuf->putHandle(makeHardPtr(0));  // UCSORTHOREF
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "UCSORTHOVIEW")));
    hBbuf->putHandle(makeHardPtr(0));  // UCSBASE
    buf->put3BitDouble(coordVar(*this, "UCSORGTOP"));
    buf->put3BitDouble(coordVar(*this, "UCSORGBOTTOM"));
    buf->put3BitDouble(coordVar(*this, "UCSORGLEFT"));
    buf->put3BitDouble(coordVar(*this, "UCSORGRIGHT"));
    buf->put3BitDouble(coordVar(*this, "UCSORGFRONT"));
    buf->put3BitDouble(coordVar(*this, "UCSORGBACK"));
    if (version < DRW::AC1021) {  // gated: DIMPOST/DIMAPOST as CP8 strings (parseDwg:2019-2022)
        buf->putCP8Text(strVar(*this, "DIMPOST"));
        buf->putCP8Text(strVar(*this, "DIMAPOST"));
    }

    // -------- DIM* values for R2000 (parseDwg:2053-2129; R14 branch dropped)
    buf->putBitDouble(dblVar(*this, "DIMSCALE", 1.0));
    buf->putBitDouble(dblVar(*this, "DIMASZ", 0.18));
    buf->putBitDouble(dblVar(*this, "DIMEXO", 0.0625));
    buf->putBitDouble(dblVar(*this, "DIMDLI", 0.38));
    buf->putBitDouble(dblVar(*this, "DIMEXE", 0.18));
    buf->putBitDouble(dblVar(*this, "DIMRND", 0.0));
    buf->putBitDouble(dblVar(*this, "DIMDLE", 0.0));
    buf->putBitDouble(dblVar(*this, "DIMTP", 0.0));
    buf->putBitDouble(dblVar(*this, "DIMTM", 0.0));
    if (version > DRW::AC1018) {  // 2007+: DIMFXL, DIMJOGANG, DIMTFILL, DIMTFILLCLR (parseDwg:2066-2070)
        buf->putBitDouble(dblVar(*this, "DIMFXL", 1.0));
        buf->putBitDouble(dblVar(*this, "DIMJOGANG", 0.0));
        buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMTFILL")));
        buf->putCmColor(version, static_cast<std::uint16_t>(intVar(*this, "DIMTFILLCLR")));
    }
    // R2000+: 6 bits then 3 BS
    buf->putBit(boolVar(*this, "DIMTOL"));
    buf->putBit(boolVar(*this, "DIMLIM"));
    buf->putBit(boolVar(*this, "DIMTIH"));
    buf->putBit(boolVar(*this, "DIMTOH"));
    buf->putBit(boolVar(*this, "DIMSE1"));
    buf->putBit(boolVar(*this, "DIMSE2"));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMTAD")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMZIN")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMAZIN")));
    if (version > DRW::AC1018) {  // 2007+: DIMARCSYM (parseDwg:2083-2085)
        buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMARCSYM")));
    }
    buf->putBitDouble(dblVar(*this, "DIMTXT", 0.18));
    buf->putBitDouble(dblVar(*this, "DIMCEN", 0.09));
    buf->putBitDouble(dblVar(*this, "DIMTSZ", 0.0));
    buf->putBitDouble(dblVar(*this, "DIMALTF", 25.4));
    buf->putBitDouble(dblVar(*this, "DIMLFAC", 1.0));
    buf->putBitDouble(dblVar(*this, "DIMTVP", 0.0));
    buf->putBitDouble(dblVar(*this, "DIMTFAC", 1.0));
    buf->putBitDouble(dblVar(*this, "DIMGAP", 0.09));
    // R2000+: DIMALTRND + 5 more DIM bits
    buf->putBitDouble(dblVar(*this, "DIMALTRND", 0.0));
    buf->putBit(boolVar(*this, "DIMALT"));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMALTD", 2)));
    buf->putBit(boolVar(*this, "DIMTOFL"));
    buf->putBit(boolVar(*this, "DIMSAH"));
    buf->putBit(boolVar(*this, "DIMTIX"));
    buf->putBit(boolVar(*this, "DIMSOXD"));
    // 3 CMC colors
    buf->putCmColor(version, static_cast<std::uint16_t>(intVar(*this, "DIMCLRD")));
    buf->putCmColor(version, static_cast<std::uint16_t>(intVar(*this, "DIMCLRE")));
    buf->putCmColor(version, static_cast<std::uint16_t>(intVar(*this, "DIMCLRT")));
    // R2000+ DIM BS family
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMADEC")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMDEC", 4)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMTDEC", 4)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMALTU", 2)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMALTTD", 2)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMAUNIT")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMFRAC")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMLUNIT", 2)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMDSEP", '.')));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMTMOVE")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMJUST")));
    buf->putBit(boolVar(*this, "DIMSD1"));
    buf->putBit(boolVar(*this, "DIMSD2"));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMTOLJ", 1)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMTZIN")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMALTZ")));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMALTTZ")));
    buf->putBit(boolVar(*this, "DIMUPT"));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMATFIT", 3)));
    if (version > DRW::AC1018) {  // 2007+: DIMFXLON (parseDwg:2134-2136)
        buf->putBit(boolVar(*this, "DIMFXLON"));
    }
    if (version > DRW::AC1021) {  // 2010+: DIMTXTDIRECTION, DIMALTMZF, DIMMZF (parseDwg:2137-2141)
        buf->putBit(boolVar(*this, "DIMTXTDIRECTION"));
        buf->putBitDouble(dblVar(*this, "DIMALTMZF", 1.0));
        buf->putBitDouble(dblVar(*this, "DIMMZF", 1.0));
    }

    // -------- DIM handles (R2000+: 5 handles) (parseDwg:2139-2148) ----------
    hBbuf->putHandle(makeHardPtr(DRW::DwgStandardTextStyleHandle));  // DIMTXSTY
    hBbuf->putHandle(makeHardPtr(0));  // DIMLDRBLK
    hBbuf->putHandle(makeHardPtr(0));  // DIMBLK
    hBbuf->putHandle(makeHardPtr(0));  // DIMBLK1
    hBbuf->putHandle(makeHardPtr(0));  // DIMBLK2
    if (version > DRW::AC1018) {  // 2007+: DIMLTYPE, DIMLTEX1, DIMLTEX2 (parseDwg:2154-2160)
        hBbuf->putHandle(makeHardPtr(0));  // DIMLTYPE
        hBbuf->putHandle(makeHardPtr(0));  // DIMLTEX1
        hBbuf->putHandle(makeHardPtr(0));  // DIMLTEX2
    }

    // -------- DIMLWD, DIMLWE (R2000+: 2 BS) (parseDwg:2159-2160) ------------
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMLWD", -2)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "DIMLWE", -2)));

    // -------- Control-handle block (parseDwg:2162-2199, 12 or 13 handles) ---------
    // vpEntHeaderCtrl is R2000 and earlier only (parseDwg skips it for AC1018+).
    hBbuf->putHandle(makeHardOwner(blockCtrl));           // BLOCK_CONTROL  (0x01)
    hBbuf->putHandle(makeHardOwner(layerCtrl));           // LAYER_CONTROL  (0x02)
    hBbuf->putHandle(makeHardOwner(styleCtrl));           // STYLE_CONTROL  (0x03)
    hBbuf->putHandle(makeHardOwner(linetypeCtrl));        // LTYPE_CONTROL  (0x05)
    hBbuf->putHandle(makeHardOwner(viewCtrl));            // VIEW_CONTROL   (0x06)
    hBbuf->putHandle(makeHardOwner(ucsCtrl));             // UCS_CONTROL    (0x07)
    hBbuf->putHandle(makeHardOwner(vportCtrl));           // VPORT_CONTROL  (0x08)
    hBbuf->putHandle(makeHardOwner(appidCtrl));           // APPID_CONTROL  (0x09)
    hBbuf->putHandle(makeHardOwner(dimstyleCtrl));        // DIMSTYLE_CONTROL (0x0A)
    if (version < DRW::AC1018) {                        // R2000 and earlier only
        hBbuf->putHandle(makeHardOwner(vpEntHeaderCtrl)); // VPORT_ENTITY_HEADER_CONTROL (0x0B)
    }
    hBbuf->putHandle(makeHardPtr(DRW::DwgAcadGroupDictionaryHandle));
    hBbuf->putHandle(makeHardPtr(0));                    // DICT ACAD_MLINESTYLE
    hBbuf->putHandle(makeHardOwner(DRW::DwgNamedObjectsDictionaryHandle));

    // -------- Post-control TSTACKALIGN/TSTACKSIZE + 3 NOD-related dict handles
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "TSTACKALIGN", 1)));
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "TSTACKSIZE", 70)));
    if (version < DRW::AC1021) {  // gated (parseDwg:2208-2211)
        buf->putCP8Text(strVar(*this, "HYPERLINKBASE"));
        buf->putCP8Text(strVar(*this, "STYLESHEET"));
    }
    hBbuf->putHandle(makeHardPtr(0));  // DICT LAYOUTS
    hBbuf->putHandle(makeHardPtr(0));  // DICT PLOTSETTINGS
    hBbuf->putHandle(makeHardPtr(0));  // DICT PLOTSTYLES
    if (version > DRW::AC1015) {         // R2004+: 2 extra dict handles (parseDwg:2219-2223)
        hBbuf->putHandle(makeHardPtr(0)); // DICT MATERIALS
        hBbuf->putHandle(makeHardPtr(0)); // DICT COLORS
    }
    if (version > DRW::AC1018) {         // 2007+: DICT VISUALSTYLE (parseDwg:2225-2228)
        hBbuf->putHandle(makeHardPtr(0)); // DICT VISUALSTYLE
    }
    if (version > DRW::AC1024) {         // 2013+: unknown handle (parseDwg:2229-2232)
        hBbuf->putHandle(makeHardPtr(0));
    }

    // -------- Flags (BL) + INSUNITS (BS) + CEPSNTYPE (BS) -------------------
    const bool extended = intVar(*this, "EXTNAMES", dwgFlags & ExtendedNames) != 0;
    buf->putBitLong(extended ? dwgFlags | ExtendedNames : dwgFlags & ~ExtendedNames);
    buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "INSUNITS")));
    std::uint16_t cepsntype = static_cast<std::uint16_t>(intVar(*this, "CEPSNTYPE"));
    buf->putBitShort(cepsntype);
    if (cepsntype == 3) {
        hBbuf->putHandle(makeHardPtr(0));  // CPSNID
    }
    if (version < DRW::AC1021) {  // gated (parseDwg:2242-2245)
        buf->putCP8Text(strVar(*this, "FINGERPRINTGUID"));
        buf->putCP8Text(strVar(*this, "VERSIONGUID"));
    }

    // -------- R2004+ RC/BS vars (parseDwg:2247-2261, version > AC1015) -------
    if (version > DRW::AC1015) {
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "SORTENTS")));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "INDEXCTL")));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "HIDETEXT")));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "XCLIPFRAME")));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "DIMASSOC")));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "HALOGAP")));
        buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "OBSCUREDCOLOR")));
        buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "INTERSECTIONCOLOR")));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "OBSCUREDLTYPE")));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "INTERSECTIONDISPLAY")));
        if (version < DRW::AC1021) {  // R2004 only (not R2007+)
            buf->putCP8Text(strVar(*this, "PROJECTNAME"));
        }
    }

    // -------- 5 reserved-block handles (parseDwg:2262-2271) -----------------
    // PAPER_SPACE, MODEL_SPACE block headers + BYLAYER, BYBLOCK, CONTINUOUS
    // linetype records.  Reserved handles 0x18, 0x17, 0x10, 0x0F, 0x11.
    hBbuf->putHandle(makeHardPtr(0x18));  // BLOCK PAPER_SPACE
    hBbuf->putHandle(makeHardPtr(0x17));  // BLOCK MODEL_SPACE
    hBbuf->putHandle(makeHardPtr(0x10));  // LTYPE BYLAYER
    hBbuf->putHandle(makeHardPtr(0x0F));  // LTYPE BYBLOCK
    hBbuf->putHandle(makeHardPtr(0x11));  // LTYPE CONTINUOUS

    // -------- R2007+ extra vars (parseDwg:2272-2310, version > AC1018) -------
    if (version > DRW::AC1018) {
        buf->putBit(boolVar(*this, "CAMERADISPLAY"));
        buf->putBitLong(0);              // unknown BL 1
        buf->putBitLong(0);              // unknown BL 2
        buf->putBitDouble(0.0);          // unknown BD
        buf->putBitDouble(dblVar(*this, "STEPSPERSEC", 2.0));
        buf->putBitDouble(dblVar(*this, "STEPSIZE", 6.0));
        buf->putBitDouble(dblVar(*this, "3DDWFPREC", 2.0));
        buf->putBitDouble(dblVar(*this, "LENSLENGTH", 50.0));
        buf->putBitDouble(dblVar(*this, "CAMERAHEIGHT", 0.0));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "SOLIDHIST", 1)));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "SHOWHIST", 1)));
        buf->putBitDouble(dblVar(*this, "PSOLWIDTH", 5.0));
        buf->putBitDouble(dblVar(*this, "PSOLHEIGHT", 80.0));
        buf->putBitDouble(dblVar(*this, "LOFTANG1", 1.5707963));  // pi/2
        buf->putBitDouble(dblVar(*this, "LOFTANG2", 1.5707963));
        buf->putBitDouble(dblVar(*this, "LOFTMAG1", 0.0));
        buf->putBitDouble(dblVar(*this, "LOFTMAG2", 0.0));
        buf->putBitShort(static_cast<std::uint16_t>(intVar(*this, "LOFTPARAM", 7)));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "LOFTNORMALS", 1)));
        buf->putBitDouble(dblVar(*this, "LATITUDE", 37.7950));
        buf->putBitDouble(dblVar(*this, "LONGITUDE", -122.394));
        buf->putBitDouble(dblVar(*this, "NORTHDIRECTION", 0.0));
        buf->putBitLong(static_cast<std::int32_t>(intVar(*this, "TIMEZONE", -8000)));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "LIGHTGLYPHDISPLAY", 1)));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "TILEMODELIGHTSYNCH", 1)));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "DWFFRAME")));
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "DGNFRAME")));
        buf->putBit(0);                  // unknown B
        buf->putCmColor(version, static_cast<std::uint16_t>(intVar(*this, "INTERFERECOLOR", 1)));
        hBbuf->putHandle(makeHardPtr(0));  // INTERFEREOBJECT VS
        hBbuf->putHandle(makeHardPtr(0));  // INTERFEREVPVS
        hBbuf->putHandle(makeHardPtr(0));  // DRAGVS
        buf->putRawChar8(static_cast<std::uint8_t>(intVar(*this, "CSHADOW")));
        buf->putBitDouble(0.0);          // unknown BD
    }

    // -------- R14+ trailing 4 BS unknowns (parseDwg:2307-2312) --------------
    buf->putBitShort(0);
    buf->putBitShort(0);
    buf->putBitShort(0);
    buf->putBitShort(0);

    // -------- R2007+ string stream (inverse of parseDwg:2329-2372) ----------
    // For R2007+ every header TV/TU string lives in a separate string stream,
    // read consecutively in field-schema order. Collect them here in that
    // exact order; dwgWriter assembles the [data][strings][footer] layout and
    // back-patches bitSize so the reader's backward scan finds them. Pre-2007
    // versions emit these inline above (gated version < AC1021).
    if (version > DRW::AC1018 && strBuf != nullptr) {
        strBuf->putUCSText(std::string());   // unknown text 1
        strBuf->putUCSText(std::string());   // unknown text 2
        strBuf->putUCSText(std::string());   // unknown text 3
        strBuf->putUCSText(std::string());   // unknown text 4
        strBuf->putUCSText(strVar(*this, "MENU"));
        strBuf->putUCSText(strVar(*this, "DIMPOST"));
        strBuf->putUCSText(strVar(*this, "DIMAPOST"));
        if (version > DRW::AC1021) {          // 2010+
            strBuf->putUCSText(strVar(*this, "DIMALTMZS"));
            strBuf->putUCSText(strVar(*this, "DIMMZS"));
        }
        strBuf->putUCSText(strVar(*this, "HYPERLINKBASE"));
        strBuf->putUCSText(strVar(*this, "STYLESHEET"));
        strBuf->putUCSText(strVar(*this, "FINGERPRINTGUID"));
        strBuf->putUCSText(strVar(*this, "VERSIONGUID"));
        strBuf->putUCSText(strVar(*this, "PROJECTNAME"));
    }

    return true;
}

int DRW_Header::measurement(const int unit) {
    switch (unit) {
        case Units::Inch:
        case Units::Foot:
        case Units::Mile:
        case Units::Microinch:
        case Units::Mil:
        case Units::Yard:
            return Units::English;

        default:
            break;
    }

    return Units::Metric;
}
