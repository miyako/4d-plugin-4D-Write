// RTF from anywhere. A tokenizer, a stack of group states and one handler for each control word; no recursion, so
// that depth is a matter of the limit only. Lengths in the file are twips.
#include "Rtf.h"
#include "core/Json.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "layout/Layout.h"
#include "render/Render.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace wr {
namespace {

using K = Object::Kind;
constexpr int kTables = 32;                       // tables inside tables
constexpr std::size_t kCells = 500000;            // of all tables, counting the places that merged cells cover

template <class T> class Shared {                 // copied when it is changed: groups are many
public:
    const T& operator*() const { return *p_; }
    const T* operator->() const { return p_.get(); }
    T& edit() { if (p_.use_count() != 1) p_ = std::make_shared<T>(*p_); return *p_; }
    void reset() { static const auto* none = new std::shared_ptr<T>(std::make_shared<T>()); p_ = *none; }
    Shared() { reset(); }
private:
    std::shared_ptr<T> p_;
};

struct Border { bool set = false, on = false; int kind = 0, width = 15, color = 0, space = 0; };            // kind: a style of property 40 with the thinnest line
struct Numbering { bool bullet = false, body = false; int format = 1, start = 1; std::u16string before, after; std::string font; };           // \pn
struct Par {
    Props p;
    Border side[5];                               // top, left, bottom, right, between
    int style = 0, list = 0, level = 0, tab = 1, shade = 0, fore = 0, back = -1;
    char16_t leader = 0;
    bool inTable = false;
    int depth = 0;                                // \itap
    std::shared_ptr<const Numbering> numbering;
};
struct Char { Props p; int font[4] = {-1, -1, -1, -1}; int style = 0, shade = 0, fore = 0, back = -1, language = 0, east = 0; };                // font: \loch, \hich, \dbch, complex scripts
struct Picture {
    enum Kind { none, blip, bitmap, metafile, mac } kind = none;
    Bytes data;
    int high = -1;
    double width = 0, height = 0, goalWidth = 0, goalHeight = 0, scaleX = 100, scaleY = 100, crop[4] = {}, rotation = 0;
    std::u16string alt;
    bool lock = true;
};
struct Shape {
    double left = 0, top = 0, right = 0, bottom = 0, rotation = 0;
    int order = 0;
    int wrap = 3, x = 1, y = 2;                   // x: 0 page, 1 margin or column; y: 0 page, 1 margin, 2 paragraph
    bool behind = false, lock = true, text = false;
    double crop[4] = {};
    std::string asset;
    std::u16string alt;
};
struct Field {
    std::u16string code, result;
    enum What { other, link, object, ruby, symbol } what = other;
    bool begun = false, captured = false;
    Object made;
    PropsPtr look;                                // of the last text in the code
};
enum class Dest : std::uint8_t { body, skip, capture, fonts, colors, picture, level, numbers };
enum class Close : std::uint8_t { none, font, style, info, header, note, text, picture, field, bookmarkStart, bookmarkEnd, list, listLevel, levelText, override_, numbering, before, after, shape, property, label, generator, defaults, key, time };
enum Inside { inStyles = -3, inLevel = -4, inStyle = -5, inInfo = -7 };
struct State {
    Dest dest = Dest::body;
    Close close = Close::none;
    std::int8_t slot = 0;                         // of Char::font: what \f sets
    bool complexText = false, hidden = false, deleted = false;
    bool ansi = false;                            // text in the code page of the file, whatever the font
    bool both = false;                            // a header for left and right pages
    std::int8_t upr = 0;
    int skip = 1;                                 // \uc
    int arg = 0;                                  // for close
    int inside = 0;                               // what the groups in this one are, as inStyles
    Shared<Char> c;
    Shared<Par> p;
    PropsPtr look, east;                          // of c, and for East Asian text when its language differs; null: not known yet
    std::shared_ptr<const Link> link;
    std::shared_ptr<Field> field;
    std::shared_ptr<std::u16string> sink;
    std::shared_ptr<Picture> picture;
    std::shared_ptr<Shape> shape;
    std::shared_ptr<std::pair<std::u16string, std::u16string>> property;         // \sp
};
struct CellDef { Border side[4]; int right = 0, vertical = 0, shade = 0, fore = 0, back = -1, pad[4] = {-1, -1, -1, -1}; bool joins = false, joinsUp = false; };
struct RowDef { int left = 0, gap = 0, height = 0, align = 0, pad[4] = {-1, -1, -1, -1}; bool header = false, keep = false; Border side[6]; CellDef next; std::vector<CellDef> cells; };
struct RawRow { std::shared_ptr<const RowDef> def; std::vector<Blocks> cells; };
struct Level { std::vector<RawRow> rows; std::vector<Blocks> cells; Blocks cell; };
struct Story {                                    // a body, header, note or text box that is being read
    Blocks out;
    std::vector<Level> levels;
    std::vector<std::shared_ptr<RowDef>> defs;    // by depth: TextEdit defines an inner row between the outer definition and \row
    Paragraph p;
    std::u16string label;                         // the text of a number, for readers without lists
    std::vector<Block> after;                     // text boxes tied to the paragraph
    int frame = 0, depth = 0;
    bool note = false, trim = false;
    std::string last;                             // the old list that the paragraph before was in
    std::string lastKey;
};
struct ListDef { List list; int id = 0; };
struct Override { int id = 0; std::vector<std::pair<bool, int>> starts; std::string list; bool restart = false; };
struct StyleDef { bool paragraph = true; int base = -1, list = 0, level = 0; Props props; std::string name, key, id; bool whole = false; };
struct Placed { PagePicture picture; std::string paragraph; std::int32_t offset = 0; int x = 0, y = 0, order = 0; };

// What the words mean. a, b: arguments of the operation.
enum class Op : std::uint8_t {
    toggle, set, off, points, underline, script, color, font, linkedFont, slot, direction, language, uc,
    parSet, parPoints, align, tab, leader, border, borderKind, shade, insert, object, dest, info, header, frame, page, section, number, list, table, cell, picture, shape, wrap, special, lost, skip, ignore
};
struct Word { Op op; int a = 0, b = 0; const char* kind = nullptr; };
enum Special {
    sPar, sLine, sSect, sCell, sNestCell, sRow, sNestRow, sPard, sPlain, sSectd, sTrowd, sItap, sIntbl, sStyle, sCharStyle, sAdditive, sBased, sSl, sSlmult, sCaps, sFs, sUp, sDn, sExpnd, sExpndtw, sHidden, sDeleted, sRevised, sKerning, sHighlight, sChftn,
    sAnsi, sMac, sPc, sPca, sAnsicpg, sDeff, sDeflang, sDeflangfe, sFcharset, sCpg, sRed, sGreen, sBlue, sUpr, sUd, sLevelNfc, sLevelStart, sListId, sOverrideStart, sLs, sIlvl, sPnFormat, sPnBullet, sPnBody, sPnStart, sPnFont, sFootAlt, sObject, sBin, sBrdrw, sBrsp, sBrdrcf, sBox, sOutline, sWidow, sUnicode,
    sYear, sMonth, sDay, sHour, sMinute, sSecond, sPageDefaults, sTabBar, sTabAt, sKey, sFn, sSbauto, sChShade, sChFore, sChBack, sRtlPar, sCocoa
};
enum Destination { dFonts, dColors, dStyles, dStyleChar, dInfo, dFootnote, dPict, dField, dFieldCode, dFieldResult, dBookStart, dBookEnd, dList, dListLevel, dLevelText, dLevelNumbers, dOverride, dLfo, dPn, dBefore, dAfter, dShape, dShapeInst, dProperty, dName, dValue, dShapeText, dLabel, dGenerator, dDefaults, dKeycode, dTime, dPicProp, dThrough, dTables, dComment };
enum PageField { pWidth, pHeight, pLeft, pRight, pTop, pBottom, pGutter, pHeader, pFooter };

const std::unordered_map<std::string_view, Word>& words() {
    static const auto* t = [] {
        auto* m = new std::unordered_map<std::string_view, Word>;
        auto add = [&](Op op, std::initializer_list<std::pair<const char*, int>> l, int b = 0, const char* kind = nullptr) { for (auto& [n, a] : l) m->emplace(n, Word{op, a, b, kind}); };
        add(Op::toggle, {{"b", prop::bold}, {"i", prop::italic}, {"shad", prop::shadow}, {"strike", prop::strike}, {"striked", prop::strike}});
        add(Op::underline, {{"ul", 1}, {"ulw", 2}, {"uldb", 3}, {"uld", 4}, {"uldash", 4}, {"uldashd", 4}, {"uldashdd", 4}, {"ulldash", 4}, {"ulth", 1}, {"ulthd", 4}, {"ulthdash", 4}, {"ulthdashd", 4}, {"ulthdashdd", 4}, {"ulthldash", 4}, {"ulwave", 1}, {"ulhwave", 1}, {"ululdbwave", 3}, {"ulnone", 0}});
        add(Op::script, {{"super", 1}, {"sub", 2}, {"nosupersub", 0}});
        add(Op::set, {{"accnone", 0}, {"acccomma", 1}, {"accdot", 2}, {"accunderdot", 2}, {"acccircle", 3}}, prop::emphasis);
        add(Op::color, {{"cf", prop::color}, {"cb", prop::backColor}, {"highlight", prop::highlight}, {"ulc", prop::underlineColor}});
        add(Op::font, {{"f", 0}});
        add(Op::linkedFont, {{"af", 0}});
        add(Op::slot, {{"loch", 0}, {"hich", 1}, {"dbch", 2}});
        add(Op::direction, {{"rtlch", 1}, {"ltrch", 0}, {"fcs", 2}});
        add(Op::language, {{"lang", 0}, {"langfe", 1}});
        add(Op::uc, {{"uc", 0}});
        add(Op::align, {{"ql", 0}, {"qc", 1}, {"qr", 2}, {"qj", 3}, {"qd", 3}, {"qt", 3}, {"qk", 3}});
        add(Op::parPoints, {{"li", prop::left}, {"ri", prop::right}, {"fi", prop::indent}, {"sb", prop::spaceBefore}, {"sa", prop::spaceAfter}});
        add(Op::parSet, {{"keepn", prop::keepNext}, {"keep", prop::keepLines}, {"pagebb", prop::pageBreakBefore}}, 1);
        add(Op::tab, {{"tqc", 2}, {"tqr", 3}, {"tqdec", 4}, {"tqdc", 4}});
        add(Op::leader, {{"tldot", '.'}, {"tlhyph", '-'}, {"tlul", '_'}, {"tlth", '_'}, {"tleq", '='}, {"tlmdot", 0xB7}});
        add(Op::border, {{"brdrt", 0}, {"brdrl", 1}, {"brdrb", 2}, {"brdrr", 3}, {"brdrbtw", 4}}, 1);
        add(Op::border, {{"clbrdrt", 0}, {"clbrdrl", 1}, {"clbrdrb", 2}, {"clbrdrr", 3}}, 2);
        add(Op::border, {{"trbrdrt", 0}, {"trbrdrl", 1}, {"trbrdrb", 2}, {"trbrdrr", 3}, {"trbrdrh", 4}, {"trbrdrv", 5}}, 3);
        add(Op::border, {{"chbrdr", 0}, {"brdrbar", 0}, {"pgbrdrt", 0}, {"pgbrdrl", 0}, {"pgbrdrb", 0}, {"pgbrdrr", 0}, {"cldglu", 0}, {"cldgll", 0}}, 4);
        add(Op::borderKind, {{"brdrs", 0}, {"brdrth", 1}, {"brdrsh", 0}, {"brdrdot", 3}, {"brdrdash", 5}, {"brdrdashsm", 4}, {"brdrdashd", 5}, {"brdrdashdd", 5}, {"brdrdashdotstr", 5}, {"brdrdb", 6}, {"brdrtriple", 8}, {"brdrthtnsg", 7}, {"brdrthtnmg", 7}, {"brdrthtnlg", 7}, {"brdrtnthsg", 9}, {"brdrtnthmg", 9}, {"brdrtnthlg", 9},
                                 {"brdrtnthtnsg", 8}, {"brdrtnthtnmg", 8}, {"brdrtnthtnlg", 8}, {"brdrhair", 11}, {"brdrwavy", 0}, {"brdrwavydb", 6}, {"brdremboss", 0}, {"brdrengrave", 0}, {"brdrinset", 0}, {"brdroutset", 0}, {"brdrframe", 0}, {"brdrnone", -1}, {"brdrnil", -1}, {"brdrtbl", -1}});
        add(Op::shade, {{"cbpat", 0}, {"cfpat", 1}, {"shading", 2}});
        add(Op::insert, {{"tab", '\t'}, {"line", '\n'}, {"lbr", '\n'}, {"page", '\f'}, {"column", 0x0E}, {"emdash", 0x2014}, {"endash", 0x2013}, {"bullet", 0x2022}, {"lquote", 0x2018}, {"rquote", 0x2019}, {"ldblquote", 0x201C}, {"rdblquote", 0x201D}, {"emspace", 0x2003}, {"enspace", 0x2002}, {"qmspace", 0x2005}, {"zwj", 0x200D}, {"zwnj", 0x200C},
                             {"ltrmark", 0x200E}, {"rtlmark", 0x200F}, {"zwbo", 0x200B}, {"zwnbo", 0x2060}});
        add(Op::object, {{"chpgn", int(K::pageNumber)}, {"chdate", int(K::dateTime)}, {"chdpl", int(K::dateTime)}, {"chdpa", int(K::dateTime)}, {"chtime", int(K::dateTime)}});
        add(Op::dest, {{"fonttbl", dFonts}, {"colortbl", dColors}, {"stylesheet", dStyles}, {"cs", dStyleChar}, {"info", dInfo}, {"footnote", dFootnote}, {"pict", dPict}, {"field", dField}, {"fldinst", dFieldCode}, {"fldrslt", dFieldResult}, {"bkmkstart", dBookStart}, {"bkmkend", dBookEnd}, {"list", dList}, {"listlevel", dListLevel}, {"leveltext", dLevelText},
                           {"levelnumbers", dLevelNumbers}, {"listoverride", dOverride}, {"lfolevel", dLfo}, {"pn", dPn}, {"pntxtb", dBefore}, {"pntxta", dAfter}, {"shp", dShape}, {"shpinst", dShapeInst}, {"shpgrp", dShapeInst}, {"sp", dProperty}, {"sn", dName}, {"sv", dValue}, {"shptxt", dShapeText}, {"listtext", dLabel}, {"pntext", dLabel}, {"generator", dGenerator},
                           {"keycode", dKeycode}, {"creatim", dTime}, {"picprop", dPicProp}, {"listtable", dTables}, {"listoverridetable", dTables}, {"shppict", dThrough}, {"nesttableprops", dThrough}, {"result", dThrough}, {"annotation", dComment}});
        m->emplace("revtim", Word{Op::dest, dTime, 1});
        m->emplace("defchp", Word{Op::dest, dDefaults, 0});
        m->emplace("defpap", Word{Op::dest, dDefaults, 1});
        add(Op::info, {{"title", 0}, {"subject", 1}, {"author", 2}, {"company", 3}, {"doccomm", 4}, {"keywords", 5}, {"category", 5}, {"manager", 5}, {"comment", 5}});
        add(Op::header, {{"header", 1}, {"headerr", 1}, {"headerl", 3}, {"headerf", 5}, {"footer", 2}, {"footerr", 2}, {"footerl", 4}, {"footerf", 6}});
        add(Op::page, {{"paperw", pWidth}, {"paperh", pHeight}, {"margl", pLeft}, {"margr", pRight}, {"margt", pTop}, {"margb", pBottom}, {"gutter", pGutter}}, 1);
        add(Op::page, {{"pgwsxn", pWidth}, {"pghsxn", pHeight}, {"marglsxn", pLeft}, {"margrsxn", pRight}, {"margtsxn", pTop}, {"margbsxn", pBottom}, {"guttersxn", pGutter}, {"headery", pHeader}, {"footery", pFooter}});
        add(Op::section, {{"sbknone", 0}, {"sbkpage", 1}, {"sbkeven", 2}, {"sbkodd", 3}, {"sbkcol", 4}, {"titlepg", 5}, {"margmirsxn", 6}, {"cols", 7}, {"colsx", 8}, {"linebetcol", 9}, {"colno", 10}, {"pgnstarts", 11}, {"pgnrestart", 12}, {"pgncont", 13}, {"stextflow", 14}, {"vertsect", 15}, {"horzsect", 16}, {"sectlinegrid", 17}, {"sectspecifyl", 18}, {"sectspecifycl", 18},
                              {"sectspecifygen", 18}, {"sectdefaultcl", 19}, {"facingp", 20}, {"margmirror", 21}, {"widowctrl", 22}, {"deftab", 23}, {"hyphauto", 24}, {"pgnstart", 25}, {"linemod", 26}, {"vertalc", 27}, {"vertalb", 27}, {"vertalj", 27}, {"vertdoc", 28}});
        add(Op::number, {{"pgndec", 0}, {"pgnlcltr", 1}, {"pgnucltr", 2}, {"pgnlcrm", 3}, {"pgnucrm", 4}, {"pgndbnum", 5}, {"pgndbnumd", 5}, {"pgndbnumt", 5}, {"pgndbnumk", 5}});
        add(Op::table, {{"trleft", 0}, {"trgaph", 1}, {"trrh", 2}, {"trhdr", 3}, {"trkeep", 4}, {"trql", 5}, {"trqc", 6}, {"trqr", 7}, {"trpaddt", 8}, {"trpaddr", 9}, {"trpaddb", 10}, {"trpaddl", 11}});
        add(Op::cell, {{"cellx", 0}, {"clmgf", 1}, {"clmrg", 2}, {"clvmgf", 3}, {"clvmrg", 4}, {"clvertalt", 5}, {"clvertalc", 6}, {"clvertalb", 7}, {"clcbpat", 8}, {"clcfpat", 9}, {"clshdng", 10}, {"clpadt", 11}, {"clpadr", 12}, {"clpadb", 13}, {"clpadl", 14}, {"cltxtbrl", 15}, {"cltxbtlr", 15}, {"cltxlrtbv", 15}, {"cltxtbrlv", 15}});
        add(Op::picture, {{"pngblip", 0}, {"jpegblip", 0}, {"emfblip", 1}, {"wmetafile", 1}, {"pmmetafile", 1}, {"macpict", 2}, {"dibitmap", 3}, {"wbitmap", 4}, {"picw", 5}, {"pich", 6}, {"picwgoal", 7}, {"pichgoal", 8}, {"picscalex", 9}, {"picscaley", 10}, {"piccropt", 11}, {"piccropr", 12}, {"piccropb", 13}, {"piccropl", 14}});
        add(Op::shape, {{"shpleft", 0}, {"shptop", 1}, {"shpright", 2}, {"shpbottom", 3}, {"shpbxpage", 4}, {"shpbxmargin", 5}, {"shpbxcolumn", 5}, {"shpbypage", 6}, {"shpbymargin", 7}, {"shpbypara", 8}, {"shpfblwtxt", 9}, {"shpwr", 10}, {"shpz", 11}});
        add(Op::special, {{"par", sPar}, {"sect", sSect}, {"cell", sCell}, {"nestcell", sNestCell}, {"row", sRow}, {"nestrow", sNestRow}, {"pard", sPard}, {"plain", sPlain}, {"sectd", sSectd}, {"trowd", sTrowd}, {"itap", sItap}, {"intbl", sIntbl}, {"s", sStyle}, {"additive", sAdditive}, {"sbasedon", sBased}, {"sl", sSl}, {"slmult", sSlmult}, {"caps", sCaps},
                              {"fs", sFs}, {"up", sUp}, {"dn", sDn}, {"expnd", sExpnd}, {"expndtw", sExpndtw}, {"v", sHidden}, {"deleted", sDeleted}, {"revised", sRevised}, {"kerning", sKerning}, {"chftn", sChftn}, {"ansi", sAnsi}, {"mac", sMac}, {"pc", sPc}, {"pca", sPca}, {"ansicpg", sAnsicpg}, {"deff", sDeff}, {"deflang", sDeflang}, {"deflangfe", sDeflangfe},
                              {"fcharset", sFcharset}, {"cpg", sCpg}, {"red", sRed}, {"green", sGreen}, {"blue", sBlue}, {"upr", sUpr}, {"ud", sUd}, {"levelnfc", sLevelNfc}, {"levelnfcn", sLevelNfc}, {"levelstartat", sLevelStart}, {"listid", sListId}, {"listoverridestartat", sOverrideStart}, {"ls", sLs}, {"ilvl", sIlvl}, {"pnlvlblt", sPnBullet}, {"pnlvlbody", sPnBody},
                              {"pnstart", sPnStart}, {"pnf", sPnFont}, {"ftnalt", sFootAlt}, {"object", sObject}, {"brdrw", sBrdrw}, {"brsp", sBrsp}, {"brdrcf", sBrdrcf}, {"box", sBox}, {"outlinelevel", sOutline}, {"u", sUnicode}, {"yr", sYear}, {"mo", sMonth}, {"dy", sDay}, {"hr", sHour}, {"min", sMinute}, {"sec", sSecond}, {"tb", sTabBar},
                              {"tx", sTabAt}, {"fn", sFn}, {"chshdng", sChShade}, {"chcfpat", sChFore}, {"chcbpat", sChBack}, {"rtlpar", sRtlPar}, {"cocoartf", sCocoa}});
        for (auto [n, a, b] : {std::tuple{"scaps", int(sCaps), 2}, {"ltrpar", int(sRtlPar), 1}, {"widctlpar", int(sWidow), 1}, {"nowidctlpar", int(sWidow), 0}, {"sbauto", int(sSbauto), int(prop::spaceBefore)}, {"saauto", int(sSbauto), int(prop::spaceAfter)}, {"alt", int(sKey), 0}, {"shift", int(sKey), 1}, {"ctrl", int(sKey), 2}, {"pndec", int(sPnFormat), 1}, {"pnlcltr", int(sPnFormat), 2},
                               {"pnucltr", int(sPnFormat), 3}, {"pnlcrm", int(sPnFormat), 4}, {"pnucrm", int(sPnFormat), 5}, {"pndbnum", int(sPnFormat), 6}, {"pndbnumd", int(sPnFormat), 6}}) m->emplace(n, Word{Op::special, a, b});
        // Destinations whose text is not of the document: known, so that nobody is told about them
        for (const char* n : {"fontemb", "fontfile", "falt", "panose", "fname", "themedata", "colorschememapping", "latentstyles", "datastore", "rsidtbl", "xmlnstbl", "mmathPr", "wgrffmtfilter", "revtbl", "listpicture", "pnseclvl", "ftnsep", "ftnsepc", "ftncn", "aftnsep", "aftnsepc", "aftncn", "nonshppict", "nonesttables", "shprslt", "objclass", "objname", "objalias",
                              "objsect", "objdata", "objtime", "blipuid", "template", "operator", "printim", "buptim", "docvar", "expandedcolortbl", "levelmarker", "listname", "liststylename", "passwordhash", "protusertbl", "ebcstart", "ebcend", "datafield", "fldtype", "hlinkbase", "filetbl", "ts", "ds", "atnid", "atnauthor", "atntime", "atndate", "atnref", "atnparent", "atrfstart",
                              "atrfend", "atnicn", "wzname", "pgptbl", "userprops", "hlfr", "hlsrc", "hlloc", "hl", "bkmkpub", "mmathPict", "cocoaextra", "gridtbl", "defformat", "propname", "staticval", "linkval", "lsdlockedexcept", "oldcprops", "oldpprops", "oldtprops", "oldsprops", "picttext"}) m->emplace(n, Word{Op::skip});
        for (auto [n, k] : {std::pair{"tc", "contentsEntry"}, {"tcn", "contentsEntry"}, {"xe", "indexEntry"}, {"moMath", "equation"}, {"moMathPara", "equation"}, {"do", "drawing"}, {"background", "background"}, {"formfield", "formField"}, {"private", "privateData"}, {"smarttag", "smartTag"}, {"factoidname", "smartTag"}}) m->emplace(n, Word{Op::lost, 0, 0, k});
        return m;
    }();
    return *t;
}

std::int64_t secondsOf(const int (&t)[6]) {
    using namespace std::chrono;
    const year_month_day y{year{t[0]}, month{unsigned(std::clamp(t[1], 1, 12))}, day{unsigned(std::clamp(t[2], 1, 31))}};
    return std::int64_t(sys_days{y}.time_since_epoch().count()) * 86400 + t[3] * 3600 + t[4] * 60 + t[5];
}
std::u16string clean(const std::u16string& s) { std::u16string t; for (char16_t c : s) if ((c >= 0x20 || c == u'\t') && c != kObject) t += c; return t; }
std::u16string trimmed(const std::u16string& s) { return toUtf16(trim(toUtf8(s))); }
bool blank(const Blocks& b) { return b.items.empty() || (b.items.size() == 1 && b.items[0].index() == 0 && std::get<ParagraphPtr>(b.items[0])->text.empty()); }

struct Stop { Err error; std::string text; };     // thrown inside the reader only

class Reader {
public:
    Reader(const Bytes& bytes, const ReadOptions& options, Report& report) : b_(bytes), options_(options), r(report) {}
    Document read() {
        d = Document::blank();
        d.settings.language = 0;
        d.settings.widow = false;
        PageSetup& p = docSection_.page;
        p.width = 612; p.height = 792; p.left = p.right = 90; p.top = p.bottom = 72; p.headerTop = p.footerBottom = 36;
        section_ = docSection_;
        states_.push_back({});
        stories_.push_back({});
        std::size_t next = 0;
        for (std::size_t ticks = 0; i_ < b_.size() && !done_; ) {
            if (++ticks >= next) { next = ticks + 20000; if (options_.stop && options_.stop()) throw Stop{Err::cancelled, {}}; }
            token();
        }
        flush();
        while (states_.size() > 2) close();       // a file that ends too early gives what it has
        finishAll();
        return std::move(d);
    }

private:
    const Bytes& b_;
    const ReadOptions& options_;
    Report& r;
    Document d;
    std::size_t i_ = 0;
    bool done_ = false, star_ = false, slotJust_ = false, cocoa_ = false, own_ = false, facing_ = false;
    int skip_ = 0;                                // characters that stand for the last \u
    std::string pending_;                         // bytes of text not decoded yet
    bool lead_ = false;                           // its last byte is the first of two
    rtf::Decoder decoder_;
    std::vector<State> states_;
    std::vector<Story> stories_;
    struct Font { std::string name; int charset = 1, page = 0; std::string shown; bool known = false; };
    std::unordered_map<int, Font> fonts_;
    int font_ = -1, defaultFont_ = 0, page_ = 1252;
    std::set<std::string> kinds_;
    std::vector<int> colors_;
    int rgb_[3] = {-1, -1, -1};
    std::unordered_map<int, StyleDef> styles_;
    StyleDef style_;
    int styleNumber_ = 0;
    std::vector<ListDef> lists_;
    std::vector<int> formats_;
    std::unordered_map<int, Override> overrides_;
    Override override_;
    int overrideNumber_ = 0;
    std::unordered_set<std::string> usedLists_;
    std::shared_ptr<Numbering> numbering_;
    std::string keys_;
    int time_[6] = {1970, 1, 1, 0, 0, 0};
    Props defaultLook_, defaultPar_, defaults_;
    bool ready_ = false;
    int languages_[2] = {0, 0};
    std::size_t cells_ = 0;
    int edgeOf_ = 0, edgeSide_ = 0;               // the border that the next words describe: 1 paragraph, 2 cell, 3 row
    Border ignored_;
    Section docSection_, section_;
    bool sectionGrid_ = false;
    int gridPitch_ = 0;
    std::optional<std::int32_t> number_;
    std::vector<Placed> placed_;

    State& st() { return states_.back(); }
    Story& story() { return stories_.back(); }
    static double pt(long long twips) { return std::clamp(double(twips) / 20, -14400.0, 14400.0); }
    void tell(Report::Loss l, std::string kind, int n = 1) {      // the kinds may come from the file: not too many
        if (!kinds_.count(kind)) { if (kinds_.size() > 100) kind = "other"; else kinds_.insert(kind); }
        r.add(l, kind, n);
    }

    // ---- tokens --------------------------------------------------------------------------------------------------------------
    static bool letter(std::uint8_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
    static int digit(std::uint8_t c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
    void token() {
        const std::uint8_t c = b_[i_++];
        if (c == '{') { flush(); skip_ = 0; open(); return; }
        if (c == '}') { flush(); skip_ = 0; if (states_.size() <= 2) done_ = true; else close(); return; }
        if (c == '\r' || c == '\n' || c == 0) return;
        if (c != '\\') {
            const Dest at = st().dest;
            if (skip_ == 0 && !lead_ && (at == Dest::body || at == Dest::capture) && c >= 0x20 && c < 0x80) {
                flush();
                if (codePage() != 42) {           // plain text goes in one piece
                    std::size_t e = i_;
                    while (e < b_.size() && b_[e] >= 0x20 && b_[e] < 0x80 && b_[e] != '\\' && b_[e] != '{' && b_[e] != '}') ++e;
                    put(std::u16string(b_.begin() + std::ptrdiff_t(i_ - 1), b_.begin() + std::ptrdiff_t(e)));
                    i_ = e;
                    return;
                }
            }
            character(c);
            return;
        }
        if (i_ >= b_.size()) return;
        const std::uint8_t k = b_[i_];
        if (letter(k)) {
            const std::size_t from = i_;
            while (i_ < b_.size() && letter(b_[i_])) ++i_;
            const std::string_view name(reinterpret_cast<const char*>(b_.data()) + from, i_ - from);
            bool minus = false, has = false;
            long long n = 0;
            if (i_ + 1 < b_.size() && b_[i_] == '-' && b_[i_ + 1] >= '0' && b_[i_ + 1] <= '9') { minus = true; ++i_; }
            while (i_ < b_.size() && b_[i_] >= '0' && b_[i_] <= '9') { has = true; n = std::min<long long>(n * 10 + b_[i_++] - '0', 2147483647); }
            if (i_ < b_.size() && b_[i_] == ' ') ++i_;
            if (minus) n = -n;
            if (name == "bin") { binary(std::size_t(std::max(0LL, n))); return; }
            if (skip_ > 0) {                      // a word for a character counts as one; any other shows that nothing stands for it
                const auto w = words().find(name);
                if (w != words().end() && w->second.op == Op::insert) { --skip_; return; }
                skip_ = 0;
            }
            flush();
            control(name, has, int(n));
            return;
        }
        ++i_;
        if (k == '\'') {
            const int a = i_ < b_.size() ? digit(b_[i_]) : -1, z = i_ + 1 < b_.size() ? digit(b_[i_ + 1]) : -1;
            if (a < 0) return;
            i_ += z < 0 ? 1 : 2;
            byte(std::uint8_t(z < 0 ? a : a << 4 | z));
            return;
        }
        if (k == '*') { star_ = true; return; }
        if (lead_ && (k == '\\' || k == '{' || k == '}')) { byte(k); return; }                  // the second byte of a character
        if (skip_ > 0) { --skip_; return; }
        flush();
        switch (k) {
            case '\\': case '{': case '}': character(k); break;
            case '~': put(u"\u00A0"); break;
            case '_': put(u"\u2011"); break;
            case '-': put(std::u16string(1, kSoftHyphen)); break;
            case '\r': if (i_ < b_.size() && b_[i_] == '\n') ++i_; [[fallthrough]];
            case '\n': control("par", false, 0); break;
            case '\t': put(u"\t"); break;
            default: break;                       // \| and \: belong to indexes
        }
    }
    void binary(std::size_t n) {
        n = std::min(n, b_.size() - i_);
        if (skip_ > 0) --skip_;
        else if (st().dest == Dest::picture && st().picture) st().picture->data.insert(st().picture->data.end(), b_.begin() + std::ptrdiff_t(i_), b_.begin() + std::ptrdiff_t(i_ + n));
        i_ += n;
    }
    void byte(std::uint8_t c) {                   // of text in a code page
        if (skip_ > 0) { --skip_; return; }
        const Dest at = st().dest;
        if (at == Dest::skip || at == Dest::picture || at == Dest::colors) return;
        if (at == Dest::level || at == Dest::numbers) if (c < 0x20 && !lead_) { flush(); if (at == Dest::level && st().sink) *st().sink += char16_t(c); return; }
        const int cp = codePage();
        if (lead_) { pending_ += char(c); lead_ = false; if (pending_.size() > 4096) flush(); return; }
        if (cp == 42) { pending_ += char(c); flush(); return; }
        if (c < 0x20 && c != '\t') { flush(); if (c == '\n' || c == '\r') { if (at == Dest::capture) put(u"\n"); } return; }
        if (c < 0x80) { flush(); character(c); return; }
        pending_ += char(c);
        lead_ = rtf::leads(cp, c);
    }
    void character(std::uint8_t c) {
        if (lead_ && skip_ == 0) { byte(c); return; }
        if (skip_ > 0) { --skip_; return; }
        State& s = st();
        if (s.dest == Dest::skip) return;
        if (s.dest == Dest::picture) {
            if (Picture* p = s.picture.get()) if (int v = digit(c); v >= 0) { if (p->high < 0) p->high = v; else { p->data.push_back(std::uint8_t(p->high << 4 | v)); p->high = -1; } }
            return;
        }
        if (s.dest == Dest::colors) {
            if (c == ';' && colors_.size() < 65536) { colors_.push_back(rgb_[0] < 0 && rgb_[1] < 0 && rgb_[2] < 0 ? -1 : std::max(0, rgb_[0]) << 16 | std::max(0, rgb_[1]) << 8 | std::max(0, rgb_[2])); rgb_[0] = rgb_[1] = rgb_[2] = -1; }
            return;
        }
        if (c >= 0x80) { byte(c); return; }
        flush();
        if (codePage() == 42 && s.dest != Dest::fonts) { pending_ += char(c); flush(); return; }
        if (s.dest == Dest::fonts && c == ';') { endFont(); return; }
        const char16_t u = c;
        put({&u, 1});
    }
    int codePage() {
        const State& s = st();
        const Font* f = nullptr;
        if (s.dest == Dest::fonts) { if (auto i = fonts_.find(font_); i != fonts_.end()) f = &i->second; }
        else {
            int n = s.c->font[s.complexText ? 3 : s.slot];
            if (n < 0) n = s.c->font[0] < 0 ? defaultFont_ : s.c->font[0];
            if (auto i = fonts_.find(n); i != fonts_.end()) f = &i->second;
        }
        if (!f || (s.ansi && s.dest == Dest::capture)) return page_;
        const int cp = f->page ? f->page : rtf::codePageOfCharset(f->charset, page_);
        return cp == 42 && s.dest == Dest::fonts ? page_ : cp;
    }
    std::string fontNow() {
        int n = st().c->font[st().complexText ? 3 : st().slot];
        return fontName(n < 0 ? (st().c->font[0] < 0 ? defaultFont_ : st().c->font[0]) : n);
    }
    void flush() {
        if (pending_.empty()) return;
        std::string s = std::move(pending_);
        pending_.clear();
        lead_ = false;
        const int cp = codePage();
        if (cp == 42) { symbols(std::u16string(s.begin(), s.end())); return; }
        put(decoder_.decode(s, cp));
    }
    void symbols(const std::u16string& s) {       // bytes of a symbol font, or the private characters that stand for them
        const std::string font = fontNow();
        for (char16_t c : s) {
            const std::uint8_t code = std::uint8_t(c);
            if (code < 0x20) continue;
            if (char32_t u = rtf::symbolOf(font, code)) { std::string t; appendUtf8(t, u); put(toUtf16(t), true); } else put(std::u16string(1, char16_t(0xF000 | code)));
        }
    }

    // ---- fonts and looks -----------------------------------------------------------------------------------------------------
    void endFont() {
        State& s = st();
        auto i = fonts_.find(font_);
        if (i == fonts_.end() || !s.sink) return;
        std::string n = trim(toUtf8(*s.sink));
        s.sink->clear();
        if (n.empty()) return;
        if (n[0] == '@') n.erase(0, 1);           // turned for vertical text
        i->second.name = n;
        i->second.known = false;
    }
    const std::string& fontName(int n) {
        static const std::string none = "Times New Roman";
        auto i = fonts_.find(n);
        if (i == fonts_.end() || i->second.name.empty()) return none;
        Font& f = i->second;
        if (f.known) return f.shown;
        f.known = true;
        f.shown = f.name;
        // TextEdit writes PostScript names. The family is what a document names.
        if (cocoa_ && !fontInstalled(f.name)) {
            std::string s = f.name.substr(0, f.name.find('-'));
            for (const char* tail : {"PSMT", "PS", "MT"}) if (std::string t = tail; s.size() > t.size() + 2 && s.compare(s.size() - t.size(), t.size(), t) == 0) { s.resize(s.size() - t.size()); break; }
            static const std::pair<const char*, const char*> names[] = {{"HiraKakuProN", "Hiragino Kaku Gothic ProN"}, {"HiraKakuPro", "Hiragino Kaku Gothic Pro"}, {"HiraMinProN", "Hiragino Mincho ProN"}, {"HiraMinPro", "Hiragino Mincho Pro"}, {"HiraMaruProN", "Hiragino Maru Gothic ProN"}, {"HiraginoSans", "Hiragino Sans"}};
            std::string spaced;
            bool family = false;                  // surely a PostScript name: the family is right even when it is not installed
            if (std::size_t cut = f.name.find('-'); cut != std::string::npos) for (const char* style : {"Bold", "Roman", "Regular", "Italic", "Oblique", "Light", "Medium"}) family = family || f.name.compare(cut + 1, std::char_traits<char>::length(style), style) == 0;
            for (std::size_t k = 0; k < s.size(); ++k) { if (k && s[k] >= 'A' && s[k] <= 'Z' && s[k - 1] >= 'a' && s[k - 1] <= 'z') spaced += ' '; spaced += s[k]; }
            for (auto& [a, z] : names) if (s == a) { spaced = z; family = true; }
            if (fontInstalled(s)) f.shown = s; else if (family || fontInstalled(spaced)) f.shown = spaced;
        }
        return f.shown;
    }
    int colorAt(int n) const { return n > 0 && std::size_t(n) < colors_.size() ? colors_[std::size_t(n)] : -1; }
    int shaded(int back, int fore, int percent) const {           // a pattern of two colours, as one colour; percent in hundredths. back: -1 not given
        const int b = back < 0 ? -1 : colorAt(back);
        if (percent <= 0) return b;
        const int f = std::max(0, colorAt(fore)), w = b < 0 ? 0xFFFFFF : b;
        int v = 0;
        for (int s = 16; s >= 0; s -= 8) v |= (((f >> s & 255) * std::min(percent, 10000) + (w >> s & 255) * (10000 - std::min(percent, 10000))) / 10000) << s;
        return v;
    }
    void prepare() {                              // when the first text comes, the tables are complete
        if (ready_) return;
        ready_ = true;
        defaults_ = {};
        defaults_.set(prop::font, fontName(defaultFont_)).set(prop::size, 12.0);
        defaults_.merge(defaultLook_).merge(defaultPar_);
        const Props all = defaults_;
        for (const Props::Item& i : all.items()) if (i.s.empty() && i.tabs.empty() && i.n == prop::fallback(i.id) && i.id != prop::size) defaults_.unset(i.id);
        d.settings.defaults = defaults_;
        const bool east = page_ == 932 || page_ == 936 || page_ == 949 || page_ == 950;
        for (int l : {east ? languages_[1] : languages_[0], languages_[0], languages_[1], int(options_.language)}) if (!d.settings.language && knownLanguage(l)) d.settings.language = l;
        if (!d.settings.language) d.settings.language = 1033;
        makeOverrides();
        makeStyles();
    }
    static bool knownLanguage(int l) { return l > 0 && l != 1024 && (l == 1033 || lcidOf(languageTagOf(l)) != 1033); }
    // What differs from the defaults of the document. What a default sets and the text does not is set to nothing.
    Props relative(Props p, bool paragraph) const {
        Props out;
        for (const Props::Item& i : p.items()) {
            const Props::Item* b = defaults_.find(i.id);
            if (b ? *b == i : i.s.empty() && i.tabs.empty() && i.n == prop::fallback(i.id)) continue;
            if (i.id == prop::tabs) out.setTabs(i.tabs); else if (!i.s.empty()) out.set(i.id, i.s); else out.set(i.id, i.n);
        }
        for (const Props::Item& i : defaults_.items()) if (prop::ofParagraph(i.id) == paragraph && i.s.empty() && i.tabs.empty() && !p.has(i.id) && i.n != prop::fallback(i.id)) out.set(i.id, prop::fallback(i.id));
        return out;
    }
    Props full(const State& s, bool style, bool east = false) {     // style: only what is given
        const Char& c = *s.c;
        Props p = c.p;
        const std::string main = c.font[0] >= 0 || !style ? fontName(c.font[0] >= 0 ? c.font[0] : defaultFont_) : std::string();
        if (!main.empty()) p.set(prop::font, main);
        for (auto [slot, id] : {std::pair{2, int(prop::fontEast)}, {3, int(prop::fontComplex)}}) if (c.font[slot] >= 0) if (const std::string f = fontName(c.font[slot]); f != main) p.set(id, f);
        if (c.back >= 0 || c.shade > 0) if (int v = shaded(c.back, c.fore, c.shade); v >= 0) p.set(prop::backColor, v);
        for (int id : {prop::color, prop::backColor, prop::highlight, prop::underlineColor}) if (p.has(id) && p.get(id) < 0 && !style) p.unset(id);
        const int l = east && c.east ? c.east : c.language;
        if (l && l != d.settings.language && l != 1024) { if (knownLanguage(l)) p.set(prop::languageTag, languageTagOf(l)); else if (l > 0 && l != 1033) tell(Report::degraded, "language"); }
        if (!style && !p.has(prop::size)) p.set(prop::size, 12.0);
        return p;
    }
    PropsPtr look(bool plainFont = false, bool east = false) {
        State& s = st();
        east = east && s.c->east && s.c->east != s.c->language;
        PropsPtr& kept = east ? s.east : s.look;
        if (kept && !plainFont) return kept;
        prepare();
        Props p = full(s, false, east);
        if (plainFont) { p.unset(prop::font); p.unset(prop::fontEast); p.set(prop::font, defaults_.text(prop::font)); }
        if (auto i = styles_.find(s.c->style); s.c->style && i != styles_.end() && !i->second.id.empty() && !i->second.paragraph) p.set(prop::style, i->second.id);
        if (s.link && s.link->type != 3) {        // the usual look of links comes from the document's settings
            const int c = p.has(prop::color) ? int(p.get(prop::color)) : -1;
            const bool usual = c == d.settings.linkColor || c == 0x0000FF || c == 0x0000EE || c == 0x0000E9;
            if (p.has(prop::underlineColor) && p.get(prop::underlineColor) == c) p.unset(prop::underlineColor);
            if (usual && p.get(prop::underline) == 1) { p.unset(prop::color); p.unset(prop::underline); }
            else if (c < 0 || p.get(prop::underline) == 0) p.set(prop::linkLook, 0);
        }
        const bool keep = p.has(prop::linkLook);
        Props out = relative(std::move(p), false);
        if (keep) out.set(prop::linkLook, 0);
        PropsPtr v = share(std::move(out));
        if (!plainFont) kept = v;
        return v;
    }
    Char& chars() { st().look = st().east = nullptr; return st().c.edit(); }
    Props& charProps() { return chars().p; }

    // ---- text ----------------------------------------------------------------------------------------------------------------
    void put(std::u16string_view t, bool plainFont = false) {
        State& s = st();
        if (t.empty()) return;
        switch (s.dest) {
            case Dest::skip: case Dest::picture: case Dest::colors: case Dest::numbers: return;
            case Dest::fonts: case Dest::level: if (s.sink) s.sink->append(t); return;
            case Dest::capture:
                if (s.sink) s.sink->append(t);
                if (s.field && s.sink.get() == &s.field->code && t.find_first_not_of(u" )") != t.npos) s.field->look = look(false, t[0] >= 0x2E80 && t[0] < 0xFE00);
                return;
            case Dest::body: break;
        }
        if (s.deleted) { return; }
        if (s.hidden) { tell(Report::stripped, "hiddenText"); return; }
        Story& y = story();
        std::u16string u;
        for (char16_t c : t) {
            if (c == kObject || (c < 0x20 && c != u'\t' && c != kLineBreak && c != kPageBreak && c != kColumnBreak) || (c >= 0x7F && c < 0xA0)) continue;
            if (y.trim) { y.trim = false; if (c == u' ' || c == u'\t') continue; }
            u += c;
        }
        append(u, look(plainFont, std::any_of(u.begin(), u.end(), [](char16_t c) { return c >= 0x2E80 && c < 0xFE00; })));
    }
    void append(const std::u16string& u, const PropsPtr& look, const std::shared_ptr<const Ruby>& ruby = nullptr) {
        if (u.empty()) return;
        Paragraph& p = story().p;
        if (p.text.size() + u.size() > 100000000) throw Stop{Err::limit, "paragraph length"};
        const auto& link = st().link;
        if (!p.runs.empty() && p.runs.back().props == look && p.runs.back().link == link && p.runs.back().ruby == ruby) p.runs.back().length += std::int32_t(u.size());
        else p.runs.push_back({std::int32_t(u.size()), look, link, ruby});
        p.text += u;
    }
    void putObject(Object o) {
        State& s = st();
        if (s.dest != Dest::body || s.deleted || s.hidden) { if (s.dest != Dest::skip && o.kind == K::picture) tell(Report::stripped, "picture"); return; }
        o.id = newId('o');
        PropsPtr l = look();
        if (o.kind == K::footnote && l->has(prop::script)) { Props p = *l; l = share(p.unset(prop::script)); }
        story().p.objects.push_back(std::make_shared<const Object>(std::move(o)));
        append(std::u16string(1, kObject), l);
    }

    // ---- paragraphs --------------------------------------------------------------------------------------------------------------
    static int borderStyle(const Border& b) {     // of property 40
        if (b.kind == 0 || b.kind == 1) { const double w = b.width / 20.0 * (b.kind ? 2 : 1); return w < 0.375 ? 11 : w < 0.75 ? 10 : w < 1.5 ? 0 : w < 2.5 ? 1 : 2; }
        return b.kind;
    }
    Props paragraphProps(const State& s) {
        const Par& q = *s.p;
        Props p = q.p;
        const Border* one = nullptr;
        static const int sides[] = {prop::borderTop, prop::borderLeft, prop::borderBottom, prop::borderRight};
        for (int i = 0; i < 5; ++i) if (q.side[i].on) {
            const Border& b = q.side[i];
            if (!one) one = &b; else if (borderStyle(b) != borderStyle(*one) || colorAt(b.color) != colorAt(one->color)) tell(Report::degraded, "paragraphBorder");
            if (i < 4) p.set(sides[i], 1); else p.set(prop::borderInTop, 1).set(prop::borderInBottom, 1);
        }
        if (one) {
            p.set(prop::borderStyle, borderStyle(*one));
            if (int c = colorAt(one->color); c >= 0) p.set(prop::borderColor, c);
            if (one->space) p.set(prop::borderSpace, pt(one->space));
        }
        if (q.back >= 0 || q.shade > 0) if (int v = shaded(q.back, q.fore, q.shade); v >= 0) p.set(prop::borderBack, v);
        if (auto i = overrides_.find(q.list); q.list && i != overrides_.end() && !i->second.list.empty()) { p.set(prop::listId, i->second.list).set(prop::listLevel, std::clamp(q.level, 0, 8) + 1); }
        return p;
    }
    void endParagraph(int depth) {                // depth: how many tables it is in
        State& s = st();
        prepare();
        Story& y = story();
        Paragraph& p = y.p;
        Props q = paragraphProps(s);
        bool listed = q.has(prop::listId);
        if (listed) {
            Override& o = overrides_[s.p->list];
            const std::string id = q.text(prop::listId);
            const bool again = !usedLists_.insert(id).second;
            if (o.restart && again) q.set(prop::listRestart, 1);
            o.restart = false;
        } else if (s.p->numbering) listed = number(*s.p->numbering, q, y);
        if (!s.p->numbering) y.last.clear();
        if (!listed && !trimmed(y.label).empty()) {              // a number that no list explains stays as text
            Paragraph l;
            l.text = y.label;
            l.runs = {{l.length(), p.runs.empty() ? look() : p.runs[0].props, nullptr, nullptr}};
            for (const Run& run : p.runs) l.runs.push_back(run);
            for (Bookmark& b : p.bookmarks) { b.first += l.length(); if (b.last >= 0) b.last += l.length(); }
            p.runs = std::move(l.runs);
            p.text = l.text + p.text;
        }
        y.label.clear();
        if (auto i = styles_.find(s.p->style); s.p->style && i != styles_.end() && i->second.paragraph && !i->second.id.empty()) q.set(prop::style, i->second.id);
        // Inside a list the indents of its level need no repeating; everywhere else zero is what is there anyway.
        std::optional<double> left, indent;
        if (const List* l = d.list(q.text(prop::listId)); l && !l->levels.empty()) {
            const ListLevel& v = l->levels[std::min<std::size_t>(std::size_t(q.get(prop::listLevel) - 1), l->levels.size() - 1)];
            if (q.has(prop::left) && (defaults_.has(prop::left) || std::fabs(q.get(prop::left) - v.indent - v.hanging) > 0.05)) left = q.get(prop::left);
            if (q.has(prop::indent) && (defaults_.has(prop::indent) || std::fabs(q.get(prop::indent) + v.hanging) > 0.05)) indent = q.get(prop::indent);
            q.unset(prop::left).unset(prop::indent);
        }
        q = relative(std::move(q), true);
        if (left) q.set(prop::left, *left);
        if (indent) q.set(prop::indent, *indent);
        for (std::size_t i = 0; i < p.text.size(); ++i) {        // halves of a character come one by one
            const bool high = p.text[i] >= 0xD800 && p.text[i] < 0xDC00, low = p.text[i] >= 0xDC00 && p.text[i] < 0xE000;
            if (high && i + 1 < p.text.size() && p.text[i + 1] >= 0xDC00 && p.text[i + 1] < 0xE000) ++i; else if (high || low) p.text[i] = 0xFFFD;
        }
        p.props = share(std::move(q));
        if (p.runs.empty()) p.runs.push_back({0, look(), nullptr, nullptr});
        for (Bookmark& b : p.bookmarks) if (b.last < 0) b.last = p.length();
        if (p.id.empty()) p.id = newId('p');
        std::vector<Block> after = std::move(y.after);
        y.after.clear();
        place(std::make_shared<const Paragraph>(std::move(p)), depth);
        y.p = {};
        y.p.runs.clear();
        for (Block& b : after) place(std::move(b), depth);
    }
    bool number(const Numbering& n, Props& q, Story& y) {        // the lists of Word 6 and WordPad
        if (n.bullet) {
            std::string t = toUtf8(n.before);
            std::u16string u = toUtf16(t);
            if (u.empty()) return false;
            char32_t c = u[0];
            if (u.size() > 1 && u[0] >= 0xD800 && u[0] < 0xDC00) c = 0x10000 + ((char32_t(u[0]) - 0xD800) << 10) + (char32_t(u[1]) & 0x3FF);
            if (c == 0xB7) c = 0x2022;
            q.set(prop::bullet, double(c));
            return true;
        }
        if (!n.body) return false;
        const std::string key = std::to_string(n.format) + toUtf8(n.before) + '\1' + toUtf8(n.after);
        if (y.last.empty() || y.lastKey != key) {
            if (d.lists.size() >= 10000) return false;
            y.lastKey = key;
            y.last = newId('l');
            d.lists.push_back({y.last, {{n.format, n.before + u"%1" + n.after, n.start, 0, 18}}});
        }
        q.set(prop::listId, y.last).set(prop::listLevel, 1);
        return true;
    }

    // ---- tables ----------------------------------------------------------------------------------------------------------------
    int depthNow() { const Par& p = *st().p; return p.inTable ? std::max(1, p.depth) : p.depth > 1 ? p.depth : 0; }
    void place(Block b, int depth) {
        Story& y = story();
        depth = std::max(0, depth);
        if (depth + y.depth > kTables) throw Stop{Err::limit, "nesting"};
        while (y.levels.size() > std::size_t(depth)) endTable();
        while (y.levels.size() < std::size_t(depth)) y.levels.push_back({});
        (depth ? y.levels.back().cell : y.out).items.push_back(std::move(b));
    }
    RowDef& definition(bool fresh = false) {
        Story& y = story();
        const std::size_t depth = std::size_t(std::clamp(depthNow(), 1, kTables));
        if (depth + std::size_t(y.depth) > std::size_t(kTables)) throw Stop{Err::limit, "nesting"};
        if (y.defs.size() <= depth) y.defs.resize(depth + 1);
        auto& p = y.defs[depth];
        if (fresh || !p) p = std::make_shared<RowDef>(); else if (p.use_count() > 1) p = std::make_shared<RowDef>(*p);
        return *p;
    }
    void endCell(int depth) {
        Story& y = story();
        if (st().dest != Dest::body) return;
        endParagraph(depth);
        Level& l = y.levels.back();
        l.cells.push_back(std::move(l.cell));
        l.cell = {};
        if (l.cells.size() > std::size_t(Limits::columns)) throw Stop{Err::limit, "table columns"};
    }
    void endRow(int depth) {
        Story& y = story();
        if (st().dest != Dest::body) return;
        if (!y.p.text.empty()) endCell(depth);
        while (y.levels.size() > std::size_t(depth)) endTable();
        if (y.levels.size() < std::size_t(depth)) return;
        Level& l = y.levels.back();
        if (!l.cell.items.empty()) { l.cells.push_back(std::move(l.cell)); l.cell = {}; }
        if (l.cells.empty()) return;
        if (l.rows.size() >= std::size_t(Limits::rows)) throw Stop{Err::limit, "table rows"};
        if (y.defs.size() <= std::size_t(depth)) y.defs.resize(std::size_t(depth) + 1);
        auto& f = y.defs[std::size_t(depth)];
        if (!f) f = std::make_shared<RowDef>();
        l.rows.push_back({f, std::move(l.cells)});
        l.cells = {};
    }
    void endTable() {
        Story& y = story();
        Level& open = y.levels.back();
        if (!open.cell.items.empty()) { open.cells.push_back(std::move(open.cell)); open.cell = {}; }
        if (!open.cells.empty()) { const std::size_t at = y.levels.size(); open.rows.push_back({at < y.defs.size() && y.defs[at] ? y.defs[at] : std::make_shared<RowDef>(), std::move(open.cells)}); }
        std::vector<RawRow> rows = std::move(open.rows);
        y.levels.pop_back();
        if (rows.empty()) return;
        (y.levels.empty() ? y.out : y.levels.back().cell).items.push_back(std::make_shared<const Table>(tableOf(rows)));
    }
    // Every cell ends at a position of its own; the columns are all positions where a cell of any row ends.
    Table tableOf(std::vector<RawRow>& rows) {
        struct Place { int from, to, cell; const CellDef* def; };
        static const CellDef none;
        std::vector<std::vector<Place>> places(rows.size());
        std::vector<int> edges;
        for (std::size_t y = 0; y < rows.size(); ++y) {
            const RowDef& f = *rows[y].def;
            int at = f.left;
            edges.push_back(at);
            for (std::size_t c = 0; c < std::max(rows[y].cells.size(), f.cells.size()); ++c) {
                const CellDef* k = c < f.cells.size() ? &f.cells[c] : &none;
                const int to = c < f.cells.size() ? std::max(k->right, at + 20) : at + 1440;
                if (k->joins && !places[y].empty()) {
                    Place& p = places[y].back();
                    p.to = to;
                    if (c < rows[y].cells.size() && !blank(rows[y].cells[c])) { auto& into = rows[y].cells[std::size_t(p.cell)].items; into.insert(into.end(), rows[y].cells[c].items.begin(), rows[y].cells[c].items.end()); }          // p.cell comes before c
                } else places[y].push_back({at, to, int(c), k});
                at = to;
            }
            for (const Place& p : places[y]) edges.push_back(p.to);
            if (edges.size() > 200000) { unify(edges); if (edges.size() > std::size_t(Limits::columns) + 1) throw Stop{Err::limit, "table columns"}; }
        }
        unify(edges);
        if (edges.size() < 2) edges.push_back(edges[0] + 1440);
        const std::size_t n = edges.size() - 1;
        if (n > std::size_t(Limits::columns)) throw Stop{Err::limit, "table columns"};
        if ((cells_ += n * rows.size()) > kCells) throw Stop{Err::limit, "table cells"};
        auto column = [&](int x) { return std::size_t(std::upper_bound(edges.begin(), edges.end(), x) - edges.begin()) - 1; };
        Table t;
        for (std::size_t i = 0; i < n; ++i) t.columns.push_back(std::clamp((edges[i + 1] - edges[i]) / 20.0, 1.0, 1e5));
        const RowDef& first = *rows[0].def;
        t.indent = pt(edges[0]);
        t.align = first.align;
        bool heading = true;
        std::vector<std::pair<std::size_t, int>> owner(n, {0, -1});         // by first column: the row of the cell above and where it ends
        for (std::size_t y = 0; y < rows.size(); ++y) {
            if ((y & 1023) == 0 && options_.stop && options_.stop()) throw Stop{Err::cancelled, {}};
            const RowDef& f = *rows[y].def;
            Row row;
            row.height = std::fabs(pt(f.height));
            row.rule = f.height > 0 ? 1 : f.height < 0 ? 2 : 0;
            row.cells.resize(n);
            if (f.header && heading) ++t.headerRows; else heading = false;
            if (f.keep) t.splitRows = false;
            std::vector<std::pair<std::size_t, int>> now(n, {0, -1});
            std::size_t filled = 0;
            auto gap = [&](std::size_t from, std::size_t to) { if (to > from) { row.cells[from].border = 0; row.cells[from].colSpan = std::int32_t(to - from); } };
            for (const Place& p : places[y]) {
                const std::size_t a = column(p.from), z = std::max(a + 1, column(p.to));
                gap(filled, a);
                filled = z;
                Cell& c = row.cells[a];
                c.colSpan = std::int32_t(z - a);
                Blocks content;
                if (std::size_t(p.cell) < rows[y].cells.size()) content = std::move(rows[y].cells[std::size_t(p.cell)]);
                if (p.def->joinsUp && y && owner[a].second == int(z)) {
                    Cell& up = t.rows[owner[a].first].cells[a];
                    ++up.rowSpan;
                    if (!blank(content)) up.content.items.insert(up.content.items.end(), content.items.begin(), content.items.end());
                    now[a] = owner[a];
                    continue;
                }
                c.content = std::move(content);
                now[a] = {y, int(z)};
                style(c, *p.def, f);
            }
            gap(filled, n);
            owner = std::move(now);
            t.rows.push_back(std::move(row));
        }
        return t;
    }
    static void unify(std::vector<int>& e) {      // widths that were rounded differently are one edge
        std::sort(e.begin(), e.end());
        std::vector<int> out;
        for (int x : e) if (out.empty() || x > out.back() + 15) out.push_back(x);
        e = std::move(out);
    }
    void style(Cell& c, const CellDef& k, const RowDef& f) {
        c.vertical = k.vertical;
        c.shading = k.back >= 0 || k.shade > 0 ? shaded(k.back, k.fore, k.shade) : -1;
        const int side = f.gap;
        for (std::size_t i = 0; i < 4; ++i) c.margins[i] = std::clamp((k.pad[i] >= 0 ? k.pad[i] : f.pad[i] >= 0 ? f.pad[i] : i % 2 ? side : 0) / 20.0, 0.0, 1000.0);
        Border b[4];
        bool given = false, differ = false;
        for (int i = 0; i < 4; ++i) { b[i] = k.side[i]; given = given || b[i].set; }
        if (!given) for (int i = 0; i < 4; ++i) b[i] = f.side[i].on ? f.side[i] : f.side[i % 2 ? 5 : 4];
        const Border* one = nullptr;
        for (const Border& x : b) if (x.on && !one) one = &x;
        c.border = 0;
        if (!one) return;
        auto width = [](const Border& x) { return x.kind == 1 ? x.width * 2 : x.kind == 11 ? std::min(x.width, 5) : x.width; };
        for (const Border& x : b) differ = differ || x.on != one->on || width(x) != width(*one) || colorAt(x.color) != colorAt(one->color);
        if (differ) tell(Report::degraded, "cellBorder");
        c.border = std::clamp(width(*one) / 20.0, 0.25, 100.0);
        c.borderColor = std::max(0, colorAt(one->color));
    }

    // ---- sections ----------------------------------------------------------------------------------------------------------------
    void setPage(int what, long long twips, Section& s) {
        const double v = std::clamp(std::fabs(double(twips) / 20), 0.0, 14400.0);        // negative: the header must not push the text
        PageSetup& p = s.page;
        switch (what) {
            case pWidth: if (v > 0) p.width = std::max(v, 36.0); break;
            case pHeight: if (v > 0) p.height = std::max(v, 36.0); break;
            case pLeft: p.left = v; break; case pRight: p.right = v; break; case pTop: p.top = v; break; case pBottom: p.bottom = v; break;
            case pGutter: p.binding = v; break; case pHeader: p.headerTop = v; break; case pFooter: p.footerBottom = v; break;
        }
    }
    Blocks takeStory() {                          // the story that ends here
        Story& y = story();
        if (!y.p.text.empty() || !y.p.bookmarks.empty() || !y.after.empty() || (y.out.items.empty() && y.levels.empty())) endParagraph(y.p.text.empty() ? 0 : depthNow());
        while (!y.levels.empty()) endTable();
        return std::move(y.out);
    }
    void endSection() {
        auto s = std::make_shared<Section>(section_);          // with the headers of the section before, unless it has its own
        s->id = newId('s');
        s->stories[0] = takeStory();
        s->firstNumber = restart_ ? number_ ? number_ : std::optional<std::int32_t>(1) : std::nullopt;
        s->grid = sectionGrid_ ? std::clamp(gridPitch_ / 20.0, 0.0, 1000.0) : 0;
        PageSetup& p = s->page;
        // Margins that leave no room would leave no page either
        if (p.left + p.right + p.binding > p.width - 18) { p.left = p.right = std::min(p.width / 4, 72.0); p.binding = 0; }
        if (p.top + p.bottom > p.height - 18) p.top = p.bottom = std::min(p.height / 4, 72.0);
        p.headerBottom = std::max(p.headerTop, p.top - 8);
        p.footerTop = std::max(p.footerBottom, p.bottom - 8);
        p.firstTop = p.top; p.firstBottom = p.bottom; p.firstHeaderTop = p.headerTop; p.firstHeaderBottom = p.headerBottom; p.firstFooterTop = p.footerTop; p.firstFooterBottom = p.footerBottom;
        if (!bodyBegun_) d.sections.clear();
        bodyBegun_ = true;
        d.sections.push_back(std::move(s));
        stories_[0] = {};
    }
    bool bodyBegun_ = false, restart_ = false;
    static bool sameText(const Blocks& a, const Blocks& b) {
        Flat x(a), y(b);
        if (x.entries().size() != y.entries().size()) return false;
        for (std::size_t i = 0; i < x.entries().size(); ++i) { const Paragraph &p = *x.entries()[i].paragraph, &q = *y.entries()[i].paragraph; if (p.text != q.text || !(*p.props == *q.props) || p.runs.size() != q.runs.size() || p.objects.size() != q.objects.size()) return false; for (std::size_t k = 0; k < p.runs.size(); ++k) if (!(*p.runs[k].props == *q.runs[k].props) || p.runs[k].length != q.runs[k].length) return false; }
        return true;
    }

    // ---- groups ------------------------------------------------------------------------------------------------------------------
    void open() {
        if (states_.size() >= std::size_t(Limits::nesting)) throw Stop{Err::limit, "nesting"};
        State& up = st();
        star_ = false;
        State s = up;
        s.close = Close::none;
        if (up.upr == 1) { s.dest = Dest::skip; up.upr = 2; }     // \upr: the first group is for old readers, the second has the Unicode
        s.upr = 0;
        const bool style = s.inside == inStyles;
        states_.push_back(std::move(s));
        if (!style) return;                       // number 0, a paragraph style, unless it says otherwise
        enter(Close::style);
        State& y = st();
        y.inside = inStyle;
        style_ = {};
        styleNumber_ = 0;
        y.c.reset(); y.p.reset(); y.look = y.east = nullptr;
    }
    void enter(Close c, Dest dest = Dest::capture) {
        State& s = st();
        s.close = c;
        s.dest = dest;
        s.ansi = c != Close::before && c != Close::after && c != Close::label;
        s.sink = std::make_shared<std::u16string>();
    }
    void begin(Close c, int frame, bool note) {   // a story of its own
        State& s = st();
        const int depth = story().depth + std::max(int(story().levels.size()), std::min(depthNow(), kTables));
        s.close = c;
        s.dest = Dest::body;
        s.p.reset();
        s.link = nullptr; s.field = nullptr; s.sink = nullptr; s.property = nullptr; s.ansi = false; s.picture = nullptr;
        s.look = s.east = nullptr;
        Story y;
        y.frame = frame; y.note = note;
        y.depth = depth;
        stories_.push_back(std::move(y));
    }
    std::string sinkText(const State& s) { return s.sink ? trim(toUtf8(*s.sink)) : std::string(); }
    void close() {
        const State s = std::move(states_.back());
        // \pard, \itap and the like in the group stay in the group, but not where a story ends
        if (s.close == Close::header || s.close == Close::note || s.close == Close::text) {
            states_.back() = s;
            states_.back().dest = Dest::body;
                Blocks b = takeStory();
            stories_.pop_back();
            states_.pop_back();
            if (s.close == Close::header) {
                if (s.both || (!facing_ && (s.arg == frameRightHeader || s.arg == frameRightFooter))) section_.stories[std::size_t(s.arg) + 2] = b;
                section_.stories[std::size_t(s.arg)] = std::move(b);
            } else if (s.close == Close::note) {
                Object o;
                o.kind = K::footnote;
                o.note = std::make_shared<const Blocks>(std::move(b));
                putObject(std::move(o));
            } else if (!blank(b)) {
                if (s.shape) s.shape->text = true;
                tell(Report::degraded, "textBox");
                auto& after = story().after;
                after.insert(after.end(), b.items.begin(), b.items.end());
            }
            return;
        }
        states_.pop_back();
        State& up = st();
        switch (s.close) {
            case Close::font: { State t = s; states_.push_back(std::move(t)); endFont(); states_.pop_back(); break; }
            case Close::style: endStyle(s); break;
            case Close::info: {
                std::string v = s.sink ? toUtf8(*s.sink) : std::string();
                std::string* to[] = {&d.info.title, &d.info.subject, &d.info.author, &d.info.company, &d.info.notes};
                if (s.arg < 5) *to[s.arg] = v; else if (!trim(v).empty()) tell(Report::stripped, "documentInfo");
                break;
            }
            case Close::picture: if (s.picture) endPicture(*s.picture, s); break;
            case Close::field: if (s.field) endField(*s.field); break;
            case Close::bookmarkStart: if (std::string n = sinkText(s); !n.empty() && n != "_GoBack" && up.dest == Dest::body) { Paragraph& p = story().p; if (p.id.empty()) p.id = newId('p'); p.bookmarks.push_back({newId('b'), n, p.length(), -1}); open_.insert(n); } break;
            case Close::bookmarkEnd:
                if (std::string n = sinkText(s); open_.erase(n)) {
                    auto& v = story().p.bookmarks;
                    bool found = false;
                    for (std::size_t k = 0; k < std::min<std::size_t>(v.size(), 1000) && !found; ++k) if (Bookmark& b = v[v.size() - 1 - k]; b.last < 0 && b.name == n) { b.last = story().p.length(); found = true; }
                    if (!found && !story().p.text.empty()) tell(Report::degraded, "bookmark");          // it ends in another paragraph; ours end with theirs
                }
                break;
            case Close::list: endList(); break;
            case Close::listLevel: endListLevel(s); break;
            case Close::levelText: if (!lists_.empty() && !lists_.back().list.levels.empty() && s.sink) lists_.back().list.levels.back().text = *s.sink; break;
            case Close::override_: overrides_[overrideNumber_] = std::move(override_); override_ = {}; break;
            case Close::numbering: if (numbering_) up.p.edit().numbering = numbering_; numbering_ = nullptr; break;
            case Close::before: if (numbering_ && s.sink) numbering_->before = *s.sink; break;
            case Close::after: if (numbering_ && s.sink) numbering_->after = *s.sink; break;
            case Close::label: if (s.sink && up.dest == Dest::body) story().label += clean(*s.sink); break;
            case Close::property: if (s.property) endProperty(s, trimmed(s.property->first), s.property->second); break;
            case Close::shape: if (s.shape) endShape(*s.shape); break;
            case Close::generator: { const std::string g = sinkText(s); own_ = g.find(rtf::kGenerator) == 0; break; }
            case Close::defaults:
                if (s.arg) { defaultPar_ = paragraphProps(s); } else { defaultLook_ = s.c->p; defaultLook_.unset(prop::kerning); if (s.c->font[0] >= 0) defaultLook_.set(prop::font, fontName(s.c->font[0])); }
                break;
            case Close::key: if (std::string k = sinkText(s); !k.empty()) keys_ += k; style_.key = keys_; keys_.clear(); break;
            case Close::time: if (time_[0] >= 1900 && time_[0] < 10000) (s.arg ? d.info.modified : d.info.created) = double(secondsOf(time_)); break;
            default: break;
        }
    }
    std::unordered_set<std::string> open_;        // bookmarks

    void endStyle(const State& s) {
        style_.name = sinkText(s);
        if (!style_.name.empty() && style_.name.back() == ';') style_.name.pop_back();
        style_.name = trim(style_.name);
        Props p = full(s, true);                  // the font table comes before the styles
        if (style_.paragraph) { p.merge(paragraphProps(s)); style_.list = s.p->list; style_.level = s.p->level; }
        style_.whole = p.has(prop::size) && s.c->font[0] >= 0;
        style_.props = std::move(p);
        if (styles_.size() < 10000) styles_[styleNumber_] = std::move(style_);
        style_ = {};
    }
    void makeStyles() {
        std::vector<int> order;
        for (auto& [n, s] : styles_) order.push_back(n);
        std::sort(order.begin(), order.end());
        // Word states a style in full. One without a font and size is written as what differs from its base.
        std::unordered_map<int, Props> flat;
        for (int n : order) {
            std::vector<int> chain;
            for (int k = n; chain.size() < 20 && styles_.count(k) && std::find(chain.begin(), chain.end(), k) == chain.end(); k = styles_[k].base) { chain.push_back(k); if (styles_[k].whole) break; }
            Props p;
            for (std::size_t i = chain.size(); i-- > 0;) if (styles_[chain[i]].paragraph == styles_[n].paragraph) p.merge(styles_[chain[i]].props);
            if (p.text(prop::languageTag) == languageTagOf(d.settings.language)) p.unset(prop::languageTag);
            if (auto i = overrides_.find(styles_[n].list); styles_[n].list && i != overrides_.end() && !i->second.list.empty()) p.set(prop::listId, i->second.list).set(prop::listLevel, std::clamp(styles_[n].level, 0, 8) + 1);
            flat[n] = std::move(p);
        }
        for (int n : order) {
            StyleDef& s = styles_[n];
            if (s.name.empty() || !s.id.empty()) continue;
            const char* reserved = s.paragraph ? (sameName(s.name, "Normal") ? "Normal" : nullptr) : sameName(s.name, "Default Text") || sameName(s.name, "Default Paragraph Font") ? "DefaultText" : nullptr;
            if (reserved) { s.id = reserved; for (Style& y : d.styles) if (y.id == reserved) { y.props = flat[n]; y.shortcut = s.key; } continue; }
            s.id = newId('y');
            d.styles.push_back({s.id, s.name, s.key, s.paragraph, false, flat[n]});
        }
    }
    void endListLevel(const State& s) {
        if (lists_.empty() || lists_.back().list.levels.empty()) return;
        ListLevel& v = lists_.back().list.levels.back();
        const Props& p = s.p->p;
        const double left = p.get(prop::left), first = p.get(prop::indent);
        v.hanging = -first;
        v.indent = left + first;
        std::u16string raw = std::move(v.text), t;
        const std::size_t n = raw.empty() ? 0 : std::min<std::size_t>(raw[0], raw.size() - 1);
        const int nfc = formats_.empty() ? 0 : formats_.back();
        bool numbered = false;
        const std::string font = s.c->font[0] >= 0 ? fontName(s.c->font[0]) : std::string();
        for (std::size_t i = 1; i <= n; ++i) {
            const char16_t c = raw[i];
            if (c < 9) { t += u'%'; t += char16_t(u'1' + c); numbered = true; }
            else if (c >= 0xF020 && c <= 0xF0FF) { if (char32_t u = rtf::symbolOf(font, std::uint8_t(c))) { std::string x; appendUtf8(x, u); t += toUtf16(x); } else t += u'\u2022'; }
            else if (c == 0xB7) t += u'\u2022';
            else if (c >= 0x20 && c != kObject) t += c;
        }
        switch (nfc) {
            case 0: v.format = 1; break; case 1: v.format = 5; break; case 2: v.format = 4; break; case 3: v.format = 3; break; case 4: v.format = 2; break;
            case 10: case 11: case 16: case 17: case 33: case 34: case 35: case 37: case 38: case 39: v.format = 6; break;
            case 23: v.format = 0; break;
            case 255: v.format = numbered ? 1 : 0; break;
            default: v.format = 1; tell(Report::degraded, "numberFormat");
        }
        if (nfc != 23 && nfc != 255 && !numbered) v.format = 0;                       // it shows no number
        v.text = std::move(t);
    }
    void endList() {
        if (lists_.empty()) return;
        List& l = lists_.back().list;
        if (l.levels.empty()) { lists_.pop_back(); return; }
        l.id = newId('l');
        d.lists.push_back(l);
    }
    void makeOverrides() {                        // each \ls names a list; one that starts elsewhere is a list of its own
        std::unordered_map<int, std::size_t> at;
        for (std::size_t i = 0; i < lists_.size(); ++i) at.emplace(lists_[i].id, i);
        std::vector<int> order;
        for (auto& [n, o] : overrides_) order.push_back(n);
        std::sort(order.begin(), order.end());
        for (int n : order) {
            Override& o = overrides_[n];
            auto i = at.find(o.id);
            if (!o.list.empty() || i == at.end()) continue;
            const List& l = lists_[i->second].list;
            List own = l;
            for (std::size_t k = 0; k < std::min(o.starts.size(), own.levels.size()); ++k) if (o.starts[k].first) { o.restart = true; own.levels[k].start = o.starts[k].second; }
            if (own == l || d.lists.size() >= 10000) { o.list = l.id; continue; }
            own.id = o.list = newId('l');
            d.lists.push_back(std::move(own));
        }
    }

    // ---- fields ------------------------------------------------------------------------------------------------------------------
    static std::vector<std::string> partsOf(const std::u16string& code) {
        std::vector<std::string> out;
        const std::string s = toUtf8(code);
        for (std::size_t i = 0; i < s.size() && out.size() < 100;) {
            if (std::uint8_t(s[i]) <= ' ') { ++i; continue; }
            std::string t;
            if (s[i] == '"') {
                t = "\"";
                for (++i; i < s.size() && s[i] != '"'; ++i) { if (s[i] == '\\' && i + 1 < s.size() && (s[i + 1] == '\\' || s[i + 1] == '"')) ++i; t += s[i]; }
                ++i;
            } else while (i < s.size() && std::uint8_t(s[i]) > ' ' && s[i] != '"') t += s[i++];
            out.push_back(std::move(t));
        }
        return out;
    }
    static std::string bare(const std::string& s) { return !s.empty() && s[0] == '"' ? s.substr(1) : s; }
    void beginResult() {
        State& s = st();
        Field& f = *s.field;
        if (f.begun) return;
        f.begun = true;
        const std::vector<std::string> v = partsOf(f.code);
        std::string name = v.empty() ? std::string() : v[0];
        for (char& c : name) if (c >= 'a' && c <= 'z') c = char(c - 32);
        auto option = [&](const char* o) -> std::string { for (std::size_t i = 1; i + 1 < v.size(); ++i) if (sameName(v[i], o)) return bare(v[i + 1]); return {}; };
        Object& x = f.made;
        const std::string star = option("\\*");
        auto number = [&] { x.numberFormat = star == "alphabetic" ? 1 : star == "ALPHABETIC" ? 2 : star == "roman" ? 3 : star == "ROMAN" || star == "Roman" ? 4 : star == "KANJINUM1" || star == "KANJINUM2" || star == "KANJINUM3" || star == "DBNUM1" || star == "CHINESENUM1" ? 5 : 0; };
        if (name == "HYPERLINK") {
            std::string target, place;
            for (std::size_t i = 1; i < v.size(); ++i) {
                if (v[i] == "\\l") { if (i + 1 < v.size()) place = bare(v[++i]); }
                else if (v[i] == "\\o" || v[i] == "\\t") ++i;
                else if (v[i][0] != '\\' && target.empty()) target = bare(v[i]);
            }
            f.what = Field::link;
            link(target, place);
        } else if (name == "PAGE") { f.what = Field::object; x.kind = K::pageNumber; number(); }
        else if (name == "NUMPAGES") { f.what = Field::object; x.kind = K::pageCount; number(); }
        else if (name == "DATE" || name == "TIME") {
            f.what = Field::object; x.kind = K::dateTime;
            dates(option("\\@"), name == "TIME", x);
        } else if (name == "TOC") { f.what = Field::object; x.kind = K::toc; }
        else if (name == "EQ" && f.code.find(u"\\s\\up") != std::u16string::npos) f.what = Field::ruby;
        else if (name == "SYMBOL") f.what = Field::symbol;
        else if (name == "MERGEFIELD") tell(Report::unresolvedFields, v.size() > 1 ? "MERGEFIELD " + bare(v[1]).substr(0, 60) : name);
        else if (!name.empty()) { std::string k; for (char c : name) if (c >= 'A' && c <= 'Z' && k.size() < 24) k += c; tell(Report::unresolvedFields, k.empty() ? "field" : k); }
        if (f.what == Field::object || f.what == Field::ruby || f.what == Field::symbol) { s.dest = Dest::capture; s.sink = std::shared_ptr<std::u16string>(s.field, &f.result); }
    }
    static void dates(const std::string& f, bool time, Object& x) {
        static const char* date[] = {"M/d/yyyy", "ddd, MMM d, yyyy", "dddd, MMMM d, yyyy", "MM/dd/yy", "MMMM d, yyyy", "MMM d, yyyy", "MM/dd/yyyy"};
        std::size_t h = std::min(f.find('H'), f.find('h'));
        std::string a = trim(f.substr(0, std::min(h, f.size()))), b = h == std::string::npos ? std::string() : f.substr(h);
        if (f.empty()) { (time ? x.timeFormat : x.dateFormat) = time ? 2 : 1; return; }
        if (!a.empty()) {
            for (int i = 0; i < 7; ++i) if (a == date[i]) x.dateFormat = i + 1;
            auto has = [&](const char* s) { return a.find(s) != std::string::npos; };
            if (!x.dateFormat) x.dateFormat = has("dddd") ? 3 : has("ddd") ? 2 : has("MMMM") || has("\xE5\xB9\xB4") ? 5 : has("MMM") ? 6 : has("MM") ? 7 : 1;
        }
        if (!b.empty()) x.timeFormat = b.find("am/pm") != std::string::npos || b.find("AM/PM") != std::string::npos ? 5 : b == "H:m:s" ? 3 : b == "H:m" ? 4 : b.find('s') != std::string::npos ? 1 : 2;
    }
    void link(const std::string& target, const std::string& place) {
        Link l;
        if (target.empty()) { if (place.empty()) return; l = {3, place, 0, false}; }
        else {
            std::string scheme, low;
            for (char c : target) if (std::uint8_t(c) > ' ') low += c;                // javascript: with a tab inside is one too
            low = lower(low);
            const std::size_t cut = low.find(':');
            if (cut != std::string::npos && cut > 1 && low.find_first_of("/\\?#") > cut) scheme = low.substr(0, cut);
            if (scheme.empty()) l.type = low.compare(0, 4, "www.") == 0 ? 1 : 2;
            else if (scheme == "file") l.type = 2;
            else if (scheme != "http" && scheme != "https" && scheme != "mailto" && scheme != "ftp" && scheme != "tel") { tell(Report::stripped, "link"); return; }
            l.target = target + (place.empty() ? "" : "#" + place);
        }
        st().link = std::make_shared<const Link>(std::move(l));
        st().look = st().east = nullptr;
    }
    void endField(Field& f) {
        if (!f.begun) {                           // a field without a result
            State s = st();
            s.field = std::shared_ptr<Field>(&f, [](Field*) {});
            states_.push_back(std::move(s));
            beginResult();
            states_.pop_back();
        }
        State& s = st();
        if (s.dest == Dest::capture) { if (f.what != Field::link && f.what != Field::other) put(f.result); return; }
        if (s.dest != Dest::body) return;
        if (f.what == Field::object) {
            if (f.made.kind == K::toc || f.made.kind == K::dateTime) f.made.cached = trim(toUtf8(f.result));
            putObject(std::move(f.made));
        } else if (f.what == Field::symbol) {
            const auto v = partsOf(f.code);
            std::string font = "Symbol";
            for (std::size_t i = 1; i + 1 < v.size(); ++i) if (v[i] == "\\f") font = bare(v[i + 1]);
            const long n = v.size() > 1 ? std::strtol(v[1].c_str(), nullptr, 0) : 0;
            if (char32_t u = n > 0 && n < 256 ? rtf::symbolOf(font, std::uint8_t(n)) : 0) { std::string t; appendUtf8(t, u); put(toUtf16(t), true); } else if (!f.result.empty()) put(f.result); else tell(Report::unresolvedFields, "SYMBOL");
        } else if (f.what == Field::ruby) ruby(f);
    }
    // EQ \* jc2 \* hps10 \o\ad(\s\up 9(reading),text)
    void ruby(const Field& f) {
        const std::u16string& s = f.code;
        std::u16string part[2];                   // the reading, then the text under it
        std::size_t i = s.find(u'(', s.find(u"\\up"));
        for (int n = 0; n < 2 && i < s.size(); ++n) {
            int depth = 0;
            for (++i; i < s.size(); ++i) {
                if (s[i] == u'\\' && i + 1 < s.size()) { part[n] += s[++i]; continue; }
                if (s[i] == u'(') ++depth;
                if (s[i] == u')' && depth-- == 0) break;
                part[n] += s[i];
            }
            if (!n) i = i < s.size() ? s.find(u',', i) : i;
        }
        part[0] = trimmed(part[0]);
        if (part[0].empty() || part[1].empty()) { put(f.result); tell(Report::unresolvedFields, "EQ"); return; }
        std::u16string base;
        for (char16_t c : part[1]) if (c >= 0x20 && c != kObject) base += c;
        const std::size_t j = s.find(u"jc");
        const int jc = j != std::u16string::npos && j + 2 < s.size() ? s[j + 2] - u'0' : 1;
        append(base, f.look ? f.look : look(), std::make_shared<const Ruby>(Ruby{clean(part[0]), jc == 0 ? 0 : jc == 3 ? 2 : jc == 4 ? 3 : 1}));
    }

    // ---- pictures ----------------------------------------------------------------------------------------------------------------
    static Bytes withHeader(const Bytes& dib) {   // a device-independent bitmap is a BMP file without its first 14 bytes
        auto u32 = [&](std::size_t i) { return i + 4 <= dib.size() ? std::uint32_t(dib[i]) | std::uint32_t(dib[i + 1]) << 8 | std::uint32_t(dib[i + 2]) << 16 | std::uint32_t(dib[i + 3]) << 24 : 0u; };
        const std::uint32_t head = u32(0);
        if (dib.size() < 40 || head < 40 || head > 200) return {};
        const int bits = dib[14] | dib[15] << 8;
        std::uint32_t colors = u32(32), masks = head == 40 && u32(16) == 3 ? 12 : 0;
        if (bits <= 8) colors = colors ? std::min(colors, 256u) : 1u << bits; else colors = std::min(colors, 256u);
        const std::uint32_t at = 14 + head + masks + colors * 4, size = std::uint32_t(dib.size()) + 14;
        Bytes b = {'B', 'M'};
        for (std::uint32_t v : {size, 0u, at}) for (int s = 0; s < 32; s += 8) b.push_back(std::uint8_t(v >> s));
        b.insert(b.end(), dib.begin(), dib.end());
        return b;
    }
    AssetPtr assetOf(Picture& p) {
        if (p.data.empty()) return nullptr;
        if (p.kind == Picture::bitmap) p.data = withHeader(p.data);
        const std::string mime = pictureInfo(p.data).mime;
        // The size is checked before anything is decoded (section 18)
        AssetPtr a;
        if (!mime.empty()) {
            a = makeAsset(p.data);
            if (a && a->mime != mime) r.converted(mime == "image/bmp" ? "BMP" : "TIFF", "PNG");
        } else if (p.kind == Picture::metafile || p.kind == Picture::mac || p.kind == Picture::blip) {
            a = makeAsset(p.data);                // TIFF
            if (a) r.converted("TIFF", "PNG");
            else if (Pixels x = systemPixels(p.data); !x.bgra.empty()) { a = makeAsset(encodePixels(x.bgra.data(), x.width, x.height, std::size_t(x.width) * 4, 1).value); r.converted(p.kind == Picture::mac ? "PICT" : "metafile", "PNG"); }
        }
        if (!a) return nullptr;
        const auto px = [](const Asset& q) { auto be = [&](std::size_t i) { return double(std::uint32_t(q.bytes[i]) << 24 | std::uint32_t(q.bytes[i + 1]) << 16 | std::uint32_t(q.bytes[i + 2]) << 8 | q.bytes[i + 3]); }; return q.mime == "image/png" ? Point{be(16), be(20)} : Point{q.width, q.height}; }(*a);
        if (px.x > 32767 || px.y > 32767 || px.x * px.y > 2e8) throw Stop{Err::limit, "picture size"};
        return a;
    }
    void endPicture(Picture& p, const State& s) {
        AssetPtr a = assetOf(p);
        p.data = {};
        if (!a) { if (s.dest != Dest::skip) tell(Report::stripped, p.kind == Picture::metafile ? "metafile" : p.kind == Picture::mac ? "pict" : "picture"); return; }
        double w = pt((long long)(p.goalWidth)), h = pt((long long)(p.goalHeight));
        if (w <= 0) w = p.kind == Picture::metafile && p.width > 0 ? p.width * 72 / 2540 : a->width;
        if (h <= 0) h = p.kind == Picture::metafile && p.height > 0 ? p.height * 72 / 2540 : a->height;
        Object o;
        o.kind = K::picture;
        for (std::size_t i = 0; i < 4; ++i) o.crop[i] = p.crop[i] / 20 / (i % 2 ? w : h);
        if (o.crop[0] + o.crop[2] > 0.99 || o.crop[1] + o.crop[3] > 0.99 || *std::min_element(o.crop.begin(), o.crop.end()) < 0) o.crop = {};        // negative: room around the picture
        o.width = std::clamp(w * (1 - o.crop[1] - o.crop[3]) * p.scaleX / 100, 1.0, 14400.0);
        o.height = std::clamp(h * (1 - o.crop[0] - o.crop[2]) * p.scaleY / 100, 1.0, 14400.0);
        o.alt = toUtf8(p.alt);
        o.rotation = p.rotation;
        o.lockAspect = p.lock;
        o.asset = d.addAsset(a);
        State& up = st();
        if (up.property && up.shape) { if (toUtf8(up.property->first).find("pib") != std::string::npos) up.shape->asset = o.asset; return; }
        putObject(std::move(o));
    }
    void endProperty(const State& s, const std::u16string& name, const std::u16string& value) {
        const std::string n = toUtf8(name);
        const double v = json::readNumber(toUtf8(value).c_str(), nullptr);
        Picture* p = s.picture.get();
        Shape* h = s.shape.get();
        if (!p && !h) return;
        if (n == "wzDescription") (p ? p->alt : h->alt) = value;
        else if (n == "rotation") (p ? p->rotation : h->rotation) = std::fmod(v / 65536, 360);
        else if (n == "fLockAspectRatio") (p ? p->lock : h->lock) = v != 0;
        else if (!p) {
            static const char* crops[] = {"cropFromTop", "cropFromRight", "cropFromBottom", "cropFromLeft"};
            for (int i = 0; i < 4; ++i) if (n == crops[i]) h->crop[i] = std::clamp(v / 65536, 0.0, 0.99);
            if (n == "posrelh") h->x = v == 1 ? 0 : 1;
            if (n == "posrelv") h->y = v == 1 ? 0 : v == 0 ? 1 : 2;
            if (n == "fBehindDocument") h->behind = v != 0;
        }
    }
    void endShape(const Shape& h) {
        if (st().dest != Dest::body) return;
        if (h.asset.empty()) { if (!h.text) tell(Report::stripped, "drawing"); return; }
        Placed x;
        PagePicture& p = x.picture;
        p.id = newId('g');
        p.asset = h.asset;
        p.alt = toUtf8(h.alt);
        p.x = pt((long long)h.left); p.y = pt((long long)h.top);
        p.width = std::clamp(pt((long long)(h.right - h.left)), 1.0, 14400.0); p.height = std::clamp(pt((long long)(h.bottom - h.top)), 1.0, 14400.0);
        p.rotation = h.rotation;
        p.behind = h.behind;
        p.lockAspect = h.lock;
        p.wrap = h.wrap == 1 ? 3 : h.wrap == 2 ? 1 : h.wrap == 4 || h.wrap == 5 ? 2 : 0;
        for (std::size_t i = 0; i < 4; ++i) p.crop[i] = h.crop[i];
        x.x = h.x; x.y = h.y; x.order = h.order;
        Story& y = story();
        if (y.note) { tell(Report::stripped, "picture"); return; }
        if (y.p.id.empty()) y.p.id = newId('p');
        x.paragraph = y.p.id;
        x.offset = y.p.length();
        switch (y.frame) { case 0: p.page = 0; break; case frameLeftHeader: case frameLeftFooter: p.page = -12; break; case frameFirstHeader: case frameFirstFooter: p.page = 1; break; default: p.page = facing_ ? -11 : -10; }
        if (y.frame && x.x) p.x += section_.page.left;
        if (y.frame && x.y) p.y += x.y == 1 ? section_.page.top : y.frame % 2 ? section_.page.headerTop : section_.page.height - section_.page.bottom;
        if (placed_.size() < 100000) placed_.push_back(std::move(x));
    }

    // ---- control words -------------------------------------------------------------------------------------------------------------
    void control(std::string_view name, bool has, int n) {
        State& s = st();
        const bool star = star_;
        const bool slotJust = slotJust_;
        star_ = slotJust_ = false;
        if (s.dest == Dest::skip) return;
        const auto& t = words();
        const auto i = t.find(name);
        if (i == t.end()) {
            if (star) { s.dest = Dest::skip; tell(Report::stripped, "unknownDestination"); }                       // as the specification says
            return;
        }
        const Word& w = i->second;
        const int v = has ? n : 1;
        switch (w.op) {
            case Op::toggle: charProps().set(w.a, v != 0); break;
            case Op::set: charProps().set(w.b, w.a); break;
            case Op::underline: charProps().set(prop::underline, v ? w.a : 0); break;
            case Op::script: charProps().set(prop::script, v ? w.a : 0); break;
            case Op::color: if (w.a == prop::backColor && s.c->back >= 0) break; if (w.a == prop::backColor && cocoa_ && n == 1) n = 0; /* TextEdit means none */ charProps().set(w.a, colorAt(n)); break;
            case Op::font:
                if (s.dest == Dest::fonts) { endFont(); font_ = n; if (fonts_.size() < 32768) fonts_[n]; break; }
                // \dbch\f3 sets the East Asian font. \f3 later on sets the font, whatever kind of text came last.
                if (!s.complexText && !(s.slot == 2 && slotJust)) s.slot = 0;
                chars().font[s.complexText ? 3 : s.slot] = n;
                break;
            case Op::linkedFont: if (s.complexText || (slotJust && s.slot != 1) || !s.slot) chars().font[s.complexText ? 3 : s.slot] = n; break;
            case Op::slot: s.slot = std::int8_t(w.a); s.complexText = false; slotJust_ = true; break;
            case Op::direction: s.complexText = w.a == 2 ? n != 0 : w.a != 0; s.slot = 0; break;
            case Op::language: (w.a ? chars().east : chars().language) = n; break;
            case Op::uc: s.skip = std::clamp(n, 0, 100); break;
            case Op::align: s.p.edit().p.set(prop::align, w.a); break;
            case Op::parPoints: s.p.edit().p.set(w.a, pt(n)); break;
            case Op::parSet: s.p.edit().p.set(w.a, v != 0); break;
            case Op::tab: s.p.edit().tab = w.a; break;
            case Op::leader: s.p.edit().leader = char16_t(w.a); break;
            case Op::border:
                edgeOf_ = w.b; edgeSide_ = w.a;
                if (Border* b = edge()) { *b = {}; b->set = true; }
                if (w.b == 4) ignored_ = {};
                break;
            case Op::borderKind: if (Border* b = edge()) { b->on = w.a >= 0; b->kind = std::max(0, w.a); boxed(); } break;
            case Op::shade: { Par& p = s.p.edit(); (w.a == 0 ? p.back : w.a == 1 ? p.fore : p.shade) = std::max(0, n); break; }
            case Op::insert: { const char16_t c = char16_t(w.a); if (s.dest == Dest::capture || s.dest == Dest::body || s.dest == Dest::level) put({&c, 1}); break; }
            case Op::object: {
                if (s.dest == Dest::capture) break;
                Object o;
                o.kind = K(w.a);
                if (o.kind == K::dateTime) { if (name == "chtime") o.timeFormat = 2; else o.dateFormat = name == "chdpl" ? 3 : name == "chdpa" ? 2 : 1; }
                putObject(std::move(o));
                break;
            }
            case Op::dest: destination(w, n); break;
            case Op::info: if (s.inside == inInfo) { enter(Close::info); s.arg = w.a; s.inside = 0; } else if (star) s.dest = Dest::skip; break;
            case Op::header: {
                static const int frames[] = {0, frameRightHeader, frameRightFooter, frameLeftHeader, frameLeftFooter, frameFirstHeader, frameFirstFooter};
                if (stories_.size() > 1) { s.dest = Dest::skip; break; }
                begin(Close::header, frames[w.a], false);
                s.arg = frames[w.a]; s.inside = 0;
                s.both = name == "header" || name == "footer";
                break;
            }
            case Op::page: if (has) { setPage(w.a, n, section_); if (w.b) setPage(w.a, n, docSection_); } break;
            case Op::section: sectionWord(w.a, n, v); break;
            case Op::number: section_.numberFormat = w.a; break;
            case Op::table: tableWord(w.a, n); break;
            case Op::cell: cellWord(w.a, n); break;
            case Op::picture: if (s.picture) pictureWord(*s.picture, w.a, n); break;
            case Op::shape:
                if (Shape* h = s.shape.get()) switch (w.a) {
                    case 0: h->left = n; break; case 1: h->top = n; break; case 2: h->right = n; break; case 3: h->bottom = n; break;
                    case 4: h->x = 0; break; case 5: h->x = 1; break; case 6: h->y = 0; break; case 7: h->y = 1; break; case 8: h->y = 2; break;
                    case 9: h->behind = n != 0; break; case 10: h->wrap = n; break; case 11: h->order = n; break;
                }
                break;
            case Op::special: special(Special(w.a), w.b, has, n, v); break;
            case Op::lost: s.dest = Dest::skip; tell(Report::stripped, w.kind); break;
            case Op::skip: if (name != "ts" && name != "ds") s.dest = Dest::skip; else if (s.inside == inStyle) { s.dest = Dest::skip; s.close = Close::none; } break;
            default: break;
        }
    }
    Border* edge() {
        State& s = st();
        if (edgeOf_ == 1) return &s.p.edit().side[edgeSide_];
        if (edgeOf_ == 2) return &definition().next.side[edgeSide_];
        if (edgeOf_ == 3) return &definition().side[edgeSide_];
        if (edgeOf_ == 5) return &s.p.edit().side[0];
        return edgeOf_ == 4 ? &ignored_ : nullptr;
    }
    void pictureWord(Picture& p, int a, int n) {
        switch (a) {
            case 0: p.kind = Picture::blip; break; case 1: p.kind = Picture::metafile; break; case 2: p.kind = Picture::mac; break; case 3: p.kind = Picture::bitmap; break; case 4: p.kind = Picture::none; break;
            case 5: p.width = n; break; case 6: p.height = n; break; case 7: p.goalWidth = n; break; case 8: p.goalHeight = n; break;
            case 9: p.scaleX = std::clamp(n, 1, 10000); break; case 10: p.scaleY = std::clamp(n, 1, 10000); break;
            default: p.crop[a - 11] = n;
        }
    }
    void tableWord(int a, int n) {
        RowDef& f = definition();
        n = std::clamp(n, -200000, 200000);
        switch (a) {
            case 0: f.left = n; break; case 1: f.gap = std::max(0, n); break; case 2: f.height = n; break; case 3: f.header = true; break; case 4: f.keep = true; break;
            case 5: f.align = 0; break; case 6: f.align = 1; break; case 7: f.align = 2; break;
            default: f.pad[a - 8] = std::max(0, n);
        }
    }
    void cellWord(int a, int n) {
        RowDef& f = definition();
        CellDef& c = f.next;
        switch (a) {
            case 0:
                c.right = std::clamp(n, -200000, 2000000);
                if (f.cells.size() >= std::size_t(Limits::columns)) throw Stop{Err::limit, "table columns"};
                f.cells.push_back(c);
                f.next = {};
                break;
            case 2: c.joins = true; break; case 4: c.joinsUp = true; break;
            case 5: c.vertical = 0; break; case 6: c.vertical = 1; break; case 7: c.vertical = 2; break;
            case 8: c.back = n; break; case 9: c.fore = n; break; case 10: c.shade = n; break;
            // Word takes clpadt for left and clpadl for top, against the specification. Only TextEdit does not follow it.
            case 11: c.pad[cocoa_ ? 0 : 3] = std::max(0, n); break; case 14: c.pad[cocoa_ ? 3 : 0] = std::max(0, n); break;
            case 12: c.pad[1] = std::max(0, n); break; case 13: c.pad[2] = std::max(0, n); break;
            case 15: tell(Report::degraded, "cellTextDirection"); break;
            default: break;
        }
    }
    void sectionWord(int a, int n, int v) {
        Section& s = section_;
        switch (a) {
            case 0: s.start = 1; break; case 1: s.start = 0; break; case 2: s.start = 2; break; case 3: s.start = 3; break;
            case 4: s.start = 0; tell(Report::degraded, "columnSection"); break;
            case 5: s.page.differentFirst = v != 0; break; case 6: s.page.facing = true; break;
            case 7: s.columns = std::clamp(n, 1, 45); break; case 8: s.columnSpace = std::clamp(pt(n), 0.0, 1000.0); break; case 9: s.separator = true; break;
            case 10: if (n == 1) tell(Report::degraded, "columnWidths"); break;
            case 11: number_ = std::clamp(n, 0, 1000000); break; case 12: restart_ = true; break; case 13: restart_ = false; break;
            case 14: s.writing = n == 1 || n == 5 ? Writing::verticalRl : Writing::horizontal; if (n == 2 || n == 3) tell(Report::degraded, "textFlow"); break;
            case 15: s.writing = Writing::verticalRl; break; case 16: s.writing = Writing::horizontal; break;
            case 17: gridPitch_ = n; break; case 18: sectionGrid_ = true; break; case 19: sectionGrid_ = false; break;
            case 20: facing_ = v != 0; docSection_.page.differentSides = s.page.differentSides = facing_; break;
            case 21: d.settings.oppositePages = v != 0; break;
            case 22: d.settings.widow = v != 0; break;
            case 23: if (n > 0) d.settings.defaultTab = pt(n); break;
            case 24: d.settings.hyphenation = v != 0; break;
            case 25: d.settings.firstPage = std::clamp(n, 0, 1000000); break;
            case 26: if (n > 0) tell(Report::degraded, "lineNumbers"); break;
            case 27: tell(Report::degraded, "pageAlignment"); break;
            case 28: docSection_.writing = s.writing = Writing::verticalRl; break;
            default: break;
        }
    }
    void destination(const Word& w, int n) {
        State& s = st();
        const bool own = s.close == Close::none;  // the group is still free
        if (s.close == Close::header || s.close == Close::note || s.close == Close::text) { s.dest = Dest::skip; tell(Report::stripped, "unknownDestination"); return; }   // it has to end the story that it began
        switch (Destination(w.a)) {
            case dFonts: enter(Close::font, Dest::fonts); break;
            case dColors: s.dest = Dest::colors; colors_.clear(); break;
            case dStyles: s.dest = Dest::numbers; s.inside = inStyles; break;
            case dStyleChar:
                if (s.inside == inStyle) { style_.paragraph = false; styleNumber_ = std::clamp(n, 0, 999999) + 1000000; break; }
                chars().style = std::clamp(n, 0, 999999) + 1000000;
                break;
            case dInfo: s.dest = Dest::numbers; s.inside = inInfo; break;
            case dFootnote:
                if (story().note || story().frame || s.dest != Dest::body || !own) { s.dest = Dest::skip; tell(Report::stripped, "footnote"); break; }
                begin(Close::note, 0, true);
                break;
            case dPict: if (s.dest == Dest::numbers) break; s.close = Close::picture; s.picture = std::make_shared<Picture>(); if (s.dest != Dest::body && !s.property) s.sink = nullptr; s.dest = Dest::picture; break;
            case dField: if (s.dest == Dest::body || s.dest == Dest::capture) { s.close = Close::field; s.field = std::make_shared<Field>(); } break;
            case dFieldCode: if (s.field) { s.dest = Dest::capture; s.sink = std::shared_ptr<std::u16string>(s.field, &s.field->code); s.close = Close::none; } else s.dest = Dest::skip; break;
            case dFieldResult: if (s.field) beginResult(); break;
            case dBookStart: enter(Close::bookmarkStart); break;
            case dBookEnd: enter(Close::bookmarkEnd); break;
            case dList: s.dest = Dest::numbers; s.close = Close::list; if (lists_.size() >= 10000) { s.dest = Dest::skip; s.close = Close::none; break; } lists_.push_back({}); break;
            case dListLevel:
                if (lists_.empty() || lists_.back().list.levels.size() >= 9) { s.dest = Dest::skip; break; }
                s.close = Close::listLevel; s.dest = Dest::numbers; s.p.reset(); s.c.reset(); lists_.back().list.levels.push_back({}); formats_.push_back(0);
                break;
            case dLevelText: if (!lists_.empty() && !lists_.back().list.levels.empty()) enter(Close::levelText, Dest::level); else s.dest = Dest::skip; break;
            case dLevelNumbers: s.dest = Dest::skip; break;
            case dOverride: s.dest = Dest::numbers; s.close = Close::override_; override_ = {}; overrideNumber_ = 0; break;
            case dLfo: if (override_.starts.size() >= 9) { s.dest = Dest::skip; break; } override_.starts.push_back({false, 1}); s.inside = inLevel; break;
            case dPn: numbering_ = std::make_shared<Numbering>(); pnFont_ = -1; s.close = Close::numbering; s.dest = Dest::numbers; break;
            case dBefore: if (numbering_) { pnFont(); enter(Close::before); } else s.dest = Dest::skip; break;
            case dAfter: if (numbering_) enter(Close::after); else s.dest = Dest::skip; break;
            case dShape: s.close = Close::shape; s.shape = std::make_shared<Shape>(); s.property = nullptr; break;
            case dShapeInst: if (!s.shape) { s.close = Close::shape; s.shape = std::make_shared<Shape>(); } break;
            case dProperty: s.close = Close::property; s.property = std::make_shared<std::pair<std::u16string, std::u16string>>(); s.dest = Dest::numbers; break;
            case dName: if (s.property) { s.dest = Dest::capture; s.sink = std::shared_ptr<std::u16string>(s.property, &s.property->first); } else s.dest = Dest::skip; break;
            case dValue: if (s.property) { s.dest = Dest::capture; s.sink = std::shared_ptr<std::u16string>(s.property, &s.property->second); } else s.dest = Dest::skip; break;
            case dShapeText: if (s.dest == Dest::body) begin(Close::text, story().frame, story().note); break;
            case dLabel: enter(Close::label); break;
            case dGenerator: enter(Close::generator); break;
            case dDefaults: s.close = Close::defaults; s.arg = w.b; s.inside = 0; s.dest = Dest::numbers; s.c.reset(); s.p.reset(); break;
            case dKeycode: enter(Close::key); keys_.clear(); break;
            case dTime: s.close = Close::time; s.arg = w.b; s.inside = 0; s.dest = Dest::numbers; { const int none[6] = {1970, 1, 1, 0, 0, 0}; std::copy(none, none + 6, time_); } break;
            case dPicProp: s.dest = Dest::numbers; s.close = Close::none; break;
            case dComment: s.dest = Dest::skip; tell(Report::stripped, "comment"); break;
            case dTables: s.dest = Dest::numbers; break;
            case dThrough: break;
        }
    }
    void pnFont() { if (pnFont_ >= 0) { chars().font[0] = pnFont_; st().slot = 0; st().complexText = false; } pnFont_ = -1; }
    int pnFont_ = -1;
    void special(Special k, int b, bool has, int n, int v) {
        State& s = st();
        const bool text = s.dest == Dest::body, caught = s.dest == Dest::capture;
        switch (k) {
            case sPar: if (text) { if (!s.deleted) endParagraph(depthNow()); } else if (caught) put(u"\n"); break;
            case sSect:
                if (!text || stories_.size() > 1) break;
                endParagraph(0);
                endSection();
                break;
            case sCell: if (text) endCell(1); else if (caught) put(u"\t"); break;
            case sNestCell: if (text) endCell(std::max(2, depthNow())); else if (caught) put(u"\t"); break;
            case sRow: if (text) endRow(1); else if (caught) put(u"\n"); break;
            case sNestRow: if (text) endRow(std::max(2, depthNow())); break;
            case sPard: s.p.reset(); edgeOf_ = 0; break;
            case sPlain: s.c.reset(); s.look = s.east = nullptr; s.slot = 0; s.complexText = false; s.hidden = false; s.deleted = false; break;
            case sSectd: { auto keep = std::move(section_.stories); section_ = docSection_; section_.stories = std::move(keep); restart_ = false; number_.reset(); sectionGrid_ = false; gridPitch_ = 0; break; }
            case sTrowd: definition(true); edgeOf_ = 0; break;
            case sItap: s.p.edit().depth = std::clamp(n, 0, 1000); break;
            case sIntbl: s.p.edit().inTable = v != 0; break;
            case sStyle: if (s.inside == inStyle) styleNumber_ = n; else s.p.edit().style = n; break;
            case sAdditive: break;
            case sBased: style_.base = n; break;
            case sSl: if (n) s.p.edit().p.set(prop::lineSpacing, pt(std::abs((long long)n))).set(prop::spacingRule, n < 0 ? 2 : 1); else s.p.edit().p.unset(prop::lineSpacing).unset(prop::spacingRule); break;
            case sSlmult:
                if (Props& p = s.p.edit().p; v && p.get(prop::spacingRule) != 0) { const double x = p.get(prop::lineSpacing) * 20 / 240; p.set(prop::lineSpacing, std::clamp(x, 0.1, 100.0)).set(prop::spacingRule, 0); }
                break;
            case sCaps: charProps().set(prop::caps, v ? (b ? b : 1) : 0); break;
            case sFs: if (n > 0) charProps().set(prop::size, std::clamp(n / 2.0, 0.5, 4000.0)); break;
            case sUp: case sDn: charProps().set(prop::script, has && !n ? 0 : k == sUp ? 1 : 2); if (n) tell(Report::degraded, "baselineShift"); break;
            case sExpnd: charProps().set(prop::spacing, std::clamp(n / 4.0, -1000.0, 1000.0)); break;
            case sExpndtw: charProps().set(prop::spacing, pt(n)); break;
            case sHidden: s.hidden = v != 0; break;
            case sDeleted: s.deleted = v != 0; if (v) tell(Report::stripped, "deletedRevision"); break;
            case sRevised: if (v) tell(Report::degraded, "insertedRevision"); break;
            case sKerning: if (own_) charProps().set(prop::kerning, n != 0); break;          // elsewhere it says from which size on; ours always kern
            case sChftn: if (text && story().note) story().trim = true; break;
            case sAnsi: page_ = 1252; break; case sMac: page_ = 10000; break; case sPc: page_ = 437; break; case sPca: page_ = 850; break;
            case sAnsicpg: if (n > 0) page_ = n; break;
            case sDeff: defaultFont_ = n; break;
            case sDeflang: languages_[0] = n; break; case sDeflangfe: languages_[1] = n; break;
            case sFcharset: if (s.dest == Dest::fonts && fonts_.count(font_)) fonts_[font_].charset = n; break;
            case sCpg: if (s.dest == Dest::fonts && fonts_.count(font_)) fonts_[font_].page = n; break;
            case sRed: case sGreen: case sBlue: if (s.dest == Dest::colors) rgb_[k - sRed] = std::clamp(n, 0, 255); break;
            case sUpr: s.upr = 1; break;
            case sLevelNfc: if (!formats_.empty()) formats_.back() = n; break;
            case sLevelStart:
                if (s.inside == inLevel && !override_.starts.empty()) override_.starts.back().second = std::clamp(n, 0, 32767);
                else if (!lists_.empty() && !lists_.back().list.levels.empty()) lists_.back().list.levels.back().start = std::clamp(n, 0, 32767);
                break;
            case sOverrideStart: if (!override_.starts.empty()) override_.starts.back().first = true; break;
            case sListId: if (inOverride()) override_.id = n; else if (!lists_.empty()) lists_.back().id = n; break;
            case sLs: if (inOverride() && s.dest == Dest::numbers) overrideNumber_ = n; else s.p.edit().list = n; break;
            case sIlvl: s.p.edit().level = n; break;
            case sPnBullet: if (numbering_) numbering_->bullet = true; break;
            case sPnBody: if (numbering_) numbering_->body = true; break;
            case sPnFormat: if (numbering_) { numbering_->format = b; } break;
            case sPnStart: if (numbering_) numbering_->start = std::clamp(n, 0, 32767); break;
            case sPnFont: pnFont_ = n; break;
            case sFootAlt: if (story().note) tell(Report::degraded, "endnote"); break;
            case sObject: tell(Report::degraded, "embeddedObject"); break;
            case sBrdrw: if (Border* e = edge()) e->width = std::clamp(n, 0, 2000); boxed(); break;
            case sBrsp: if (Border* e = edge()) e->space = std::clamp(n, 0, 20000); boxed(); break;
            case sBrdrcf: if (Border* e = edge()) e->color = n; boxed(); break;
            case sBox: edgeOf_ = 5; { Border b; b.set = b.on = true; s.p.edit().side[0] = b; } boxed(); break;
            case sOutline: s.p.edit().p.set(prop::outline, n >= 0 && n < 9 ? n + 1 : 0); break;
            case sWidow: if (b && v) d.settings.widow = true; s.p.edit().p.set(prop::widow, b && v); break;
            case sUnicode: unicode(n); break;
            case sYear: case sMonth: case sDay: case sHour: case sMinute: case sSecond: time_[k - sYear] = std::clamp(n, 0, 9999); break;
            case sTabAt: case sTabBar: {
                Par& p = s.p.edit();
                std::vector<Tab> t = p.p.tabs();
                if (t.size() < 100) { t.push_back({pt(n), k == sTabBar ? 5 : p.tab, p.leader ? std::u16string(1, p.leader) : std::u16string()}); p.p.setTabs(std::move(t)); }
                p.tab = 1; p.leader = 0;
                break;
            }
            case sKey: keys_ += b == 0 ? "Alt+" : b == 1 ? "Shift+" : "Ctrl+"; break;
            case sFn: keys_ += "F" + std::to_string(n); break;
            case sSbauto: if (v) s.p.edit().p.set(b, 14.0); break;
            case sChShade: chars().shade = std::max(0, n); break; case sChFore: chars().fore = n; break; case sChBack: chars().back = std::max(0, n); break;
            case sCocoa: cocoa_ = true; break;
            case sRtlPar: s.p.edit().p.set(prop::rtl, b ? 0 : 1); break;
            default: break;
        }
    }
    void boxed() { if (edgeOf_ == 5) { Par& p = st().p.edit(); for (int i = 1; i < 4; ++i) p.side[i] = p.side[0]; } }         // \box: what it says goes for all sides
    bool inOverride() const { for (std::size_t i = states_.size(); i-- > 0;) if (states_[i].close == Close::override_) return true; return false; }
    void unicode(int n) {
        State& s = st();
        const char16_t c = char16_t(n < 0 ? n + 65536 : n);
        if (n > 65535) { std::string t; appendUtf8(t, n > 0x10FFFF ? 0xFFFDu : std::uint32_t(n)); put(toUtf16(t)); }
        else if (c >= 0xF020 && c <= 0xF0FF && s.dest != Dest::level && s.dest != Dest::fonts) symbols(std::u16string(1, c));
        else put({&c, 1});
        skip_ = s.skip;
    }

    // ---- the end ----------------------------------------------------------------------------------------------------------------
    void finishAll() {
        prepare();
        endSection();
        if (decoder_.missing) tell(Report::degraded, "codePage");
        for (SectionPtr& p : d.sections) if (p->page.differentSides) {                  // the same on both sides is no difference
            auto s = std::make_shared<Section>(*p);
            if (sameText(s->stories[frameRightHeader], s->stories[frameLeftHeader]) && sameText(s->stories[frameRightFooter], s->stories[frameLeftFooter])) { s->page.differentSides = false; s->stories[frameLeftHeader] = s->stories[frameLeftFooter] = {}; }
            p = std::move(s);
        } else if (!blank(p->stories[frameLeftHeader]) || !blank(p->stories[frameLeftFooter])) { auto s = std::make_shared<Section>(*p); s->stories[frameLeftHeader] = s->stories[frameLeftFooter] = {}; p = std::move(s); }
        if (own_) for (List& l : d.lists) while (l.levels.size() > 1) {               // our writer adds levels up to nine
            const std::size_t n = l.levels.size();
            if (l.levels.back() == ListLevel{1, u"%" + std::u16string(1, char16_t(u'0' + n)) + u".", 1, 24.0 * double(n - 1), 18}) l.levels.pop_back(); else break;
        }
        d.fonts = {defaults_.text(prop::font)};
        finish(d);
        pagePictures();
        for (const std::string& f : d.fonts) if (!fontInstalled(f)) r.font(f, substituteFor(f));
    }
    void pagePictures() {                         // pictures tied to a paragraph go to the page that it is on
        if (placed_.empty()) return;
        std::stable_sort(placed_.begin(), placed_.end(), [](const Placed& a, const Placed& b) { return a.order < b.order; });
        std::unordered_map<std::string, std::int32_t> at;
        LayoutPtr l;
        for (Placed& x : placed_) {
            PagePicture& p = x.picture;
            if (!p.page) {
                if (!l) {
                    const Flat flat(d, {});
                    for (const Entry& e : flat.entries()) at[e.paragraph->id] = e.start;
                    l = Layout::of(d, false, nullptr, options_.stop);
                    if (!l || (options_.stop && options_.stop())) throw Stop{Err::cancelled, {}};
                }
                const auto i = at.find(x.paragraph);
                Layout::Caret c = i == at.end() ? Layout::Caret{} : l->caret({}, i->second + x.offset);
                if (c.page < 0 || c.page >= l->pages()) { p.page = d.settings.firstPage; }
                else {
                    const Page& g = l->page(c.page);
                    p.page = g.number;
                    if (x.x) p.x += g.text.x;
                    if (x.y) p.y += x.y == 1 ? g.text.y : c.rect.y;
                }
            }
            // The same picture on left and right pages is one on every page; sections repeat their headers.
            bool known = false;
            for (std::size_t k = d.pictures.size(); k-- > 0 && d.pictures.size() - k < 100;) {
                PagePicture q = d.pictures[k];
                const std::int32_t page = q.page;
                q.id = p.id; q.page = p.page;
                if (page < 0 && p.page < 0 && q == p) { if (page != p.page) d.pictures[k].page = -10; known = true; break; }
            }
            if (!known) d.pictures.push_back(p);
        }
    }
};

}  // namespace

Loaded readRtf(const Bytes& b, const ReadOptions& o, Report& r) {
    r.source = "RTF";
    Loaded l;
    if (b.size() > Limits::total) { l.error = Err::limit; l.text = "size"; return l; }
    std::size_t at = 0;
    while (at < b.size() && at < 16 && b[at] != '{') ++at;       // a byte order mark or blanks
    static const char head[] = "{\\rtf";
    if (b.size() < at + 5 || !std::equal(head, head + 5, b.begin() + std::ptrdiff_t(at))) { l.error = Err::blob; return l; }
    try { l.document = Reader(b, o, r).read(); }
    catch (const Stop& e) { l = {}; l.error = e.error; l.text = e.text; }
    catch (const std::bad_alloc&) { l = {}; l.error = Err::memory; }
    catch (const std::exception& e) { l = {}; l.error = Err::blob; l.text = e.what(); }
    return l;
}

}  // namespace wr
