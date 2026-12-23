// References, links and pictures.
#include "Internal.h"
#include <algorithm>
#include <cmath>

namespace wr {
namespace detail {

double insertedWidth(Area& a, Object& o) {
    const Asset& x = *a.document.assets.at(o.asset);
    double limit = std::max(20.0, textWidth(a.section())), scale = x.width > limit ? limit / x.width : 1;
    o.width = std::max(1.0, x.width * scale);
    o.height = std::max(1.0, x.height * scale);
    return o.width;
}

namespace {
using K = Object::Kind;

ObjectPtr selected(Ctx& c, Area& a, std::initializer_list<K> kinds) {
    (void)c;
    ObjectPtr o = a.selectedObject();
    if (o) for (K k : kinds) if (o->kind == k) return o;
    return nullptr;
}
// Inserts an object and computes it when it is a reference.
void put(Ctx& c, Object o) {
    Area& a = *c.area;
    o.id = newId('o');
    std::string id = o.id;
    bool compute = o.reference() || o.kind == K::dateTime;
    a.change("undo.insert", [&] { a.insert(std::move(o)); });
    if (!compute) return;
    AreaPtr p = c.area;
    Err e = c.unlocked([&] { return computeReferences(c.host, p, id); });
    // An expression without a value yet is what templates are made of. Computing and validating report it.
    if (e == Err::cooperative || e == Err::untrusted) fail(e);
}
void formats(Ctx& c, Object& o, std::size_t k) {
    o.format = c.s(k);
    o.dateFormat = c.i(k + 1);
    o.timeFormat = c.i(k + 2);
    require(o.dateFormat >= 0 && o.dateFormat <= 7 && o.timeFormat >= 0 && o.timeFormat <= 5, Err::numberFormat);
}
void getReference(Ctx& c) {
    Area& a = c.look();
    ObjectPtr o = selected(c, a, {K::field, K::expression});
    c.out(1, o ? o->table : 0); c.out(2, o ? o->field : 0); c.out(3, o && o->kind == K::expression ? o->source : std::string()); c.out(4, !o ? 0 : o->kind == K::field ? 1 : 2);
    c.out(5, o ? o->format : std::string()); c.out(6, o ? o->dateFormat : 0); c.out(7, o ? o->timeFormat : 0);
}
void insertExpression(Ctx& c) {
    c.open();
    Object o;
    o.kind = K::expression;
    o.source = c.s(1);
    require(!trim(o.source).empty(), Err::expression);
    formats(c, o, 2);
    put(c, std::move(o));
}
void insertField(Ctx& c) {
    c.open();
    Object o;
    o.kind = K::field;
    o.table = c.i(1); o.field = c.i(2);
    auto f = c.unlocked([&] { return c.host.fieldInfo(o.table, o.field); });
    check(f.error);
    require(f.value.type != FieldInfo::Type::blob, Err::blobField);
    o.tableName = f.value.table; o.fieldName = f.value.field;
    formats(c, o, 3);
    put(c, std::move(o));
}
void insertPictureArea(Ctx& c) {                  // the result is the error, too
    auto done = [&](Err e) { c.result(Arg{std::int32_t(e)}); if (e != Err::ok) fail(e); };
    AreaPtr p = Registry::shared().get(c.i(0));
    if (!p) return done(Err::area);
    Area& a = c.open();
    Bytes b = documentInPng(c.picture(1));
    std::int32_t where = c.i(2);
    if (b.empty()) return done(Err::noDocument);
    if (where != 0 && where != 1) return done(Err::parameter3);
    Loaded l = readNative(b);
    if (l.error != Err::ok) return done(l.error);
    a.change("undo.insert", [&] {
        auto f = readFragment(b, a.document);
        if (!f) return;
        renewIds(f.value);
        if (where == 1) { a.selectStory({}); a.selection.anchor = a.selection.caret = a.length(); }
        a.insertPieces(std::move(f.value));
    });
    done(Err::ok);
}
void insertPageNumber(Ctx& c) {
    c.open();
    std::int32_t f = c.i(1), t = c.i(2);
    require(f >= 0 && f <= 5, Err::numberFormat);
    require(t == 0 || t == 1, Err::parameter3);
    Object o;
    o.kind = t ? K::pageCount : K::pageNumber;
    o.numberFormat = f;
    put(c, std::move(o));
}
void pageNumberFormat(Ctx& c) {
    ObjectPtr o = selected(c, c.look(), {K::pageNumber, K::pageCount});
    require(o != nullptr, Err::unavailable);
    c.out(1, o->numberFormat); c.out(2, std::int32_t(o->kind == K::pageCount));
}
void insertDateTime(Ctx& c) {
    c.open();
    Object o;
    o.kind = K::dateTime;
    o.dateFormat = c.i(1); o.timeFormat = c.i(2);
    require(o.dateFormat >= 0 && o.dateFormat <= 7, Err::parameter2);
    require(o.timeFormat >= 0 && o.timeFormat <= 5 && o.dateFormat + o.timeFormat > 0, Err::parameter3);
    put(c, std::move(o));
}
void dateTimeFormat(Ctx& c) { ObjectPtr o = selected(c, c.look(), {K::dateTime}); require(o != nullptr, Err::unavailable); c.out(1, o->dateFormat); c.out(2, o->timeFormat); }
void insertCode(Ctx& c, K kind) { c.open(); Object o; o.kind = kind; o.source = c.s(1); require(!o.source.empty(), Err::expression); put(c, std::move(o)); }
void insertHtml(Ctx& c) { insertCode(c, K::html); }
void insertRtf(Ctx& c) { insertCode(c, K::rtf); }
void getHtml(Ctx& c) { ObjectPtr o = selected(c, c.look(), {K::html}); c.result(Arg{o ? o->source : std::string()}); }
void getRtf(Ctx& c) { ObjectPtr o = selected(c, c.look(), {K::rtf}); c.result(Arg{o ? o->source : std::string()}); }

void insertHyperlink(Ctx& c) {
    Area& a = c.open();
    std::int32_t type = c.i(1);
    require(type >= 0 && type <= 2, Err::parameter2);
    std::string label = c.s(3), content = c.s(4);
    if (label.empty()) label = content;
    require(!label.empty(), Err::parameter4);
    a.change("undo.insert", [&] {
        Run look = a.look();
        look.link = std::make_shared<const Link>(Link{type, content, c.i(5), false});
        Props p = *look.props;
        look.props = share(p.set(prop::linkLook, c.i(2) == 1 ? 1 : 0));
        a.typing = look;
        std::u16string t = toUtf16(label);
        for (char16_t& x : t) if (x == u'\r' || x == u'\n') x = u' ';
        a.insertText(t);
    });
}
void getHyperlink(Ctx& c) {
    Area& a = c.look();
    Range r = a.range();
    const Entry& e = a.flat().entries()[a.flat().indexAt(r.first)];
    std::int32_t at = e.start;
    for (std::size_t i = 0; i < e.paragraph->runs.size(); ++i) {
        const Run& x = e.paragraph->runs[i];
        std::int32_t end = at + x.length;
        if (x.link && at <= r.first && (end > r.first || (r.empty() && end == r.first && (i + 1 == e.paragraph->runs.size() || e.paragraph->runs[i + 1].link != x.link)))) {
            // The whole label, which may have several looks.
            std::int32_t from = at, to = end;
            for (std::size_t k = i; k-- > 0 && e.paragraph->runs[k].link == x.link;) from -= e.paragraph->runs[k].length;
            for (std::size_t k = i + 1; k < e.paragraph->runs.size() && e.paragraph->runs[k].link == x.link; ++k) to += e.paragraph->runs[k].length;
            c.out(1, std::min(x.link->type, 2)); c.out(2, std::int32_t(x.props->get(prop::linkLook) != 0)); c.out(3, toUtf8(a.flat().text({from, to}))); c.out(4, x.link->target); c.out(5, x.link->value);
            return;
        }
        at = end;
    }
    fail(Err::unavailable);
}

// ---- pictures ------------------------------------------------------------------------------------------------------------------------------

std::string addPicture(Area& a, const Bytes& b) {
    require(!b.empty(), Err::picture);
    AssetPtr x = makeAsset(b);
    require(x != nullptr, Err::pictureFormat);
    return a.document.addAsset(x);
}
double inUnit(Area& a, double points) { return std::round(a.toUnit(points) * 1e6) / 1e6; }
PagePicture& inPage(Ctx& c, Area& a, std::size_t k) { PagePicture* p = a.pagePicture(c.i(k)); require(p != nullptr, Err::pictureNumber); return *p; }
void insertPicture(Ctx& c) {
    Area& a = c.open();
    std::int32_t to = c.i(2);
    require(to >= 0 || to == -11 || to == -12 || to == -4, Err::destination);
    const Bytes& b = c.picture(1);
    require(!b.empty(), Err::picture);
    a.change("undo.insert", [&] {
        std::string asset = addPicture(a, b);
        if (to == 0) { Object o; o.kind = K::picture; o.id = newId('o'); o.asset = asset; insertedWidth(a, o); a.insert(std::move(o)); return; }
        const Asset& x = *a.document.assets.at(asset);
        PagePicture p;
        p.id = newId('g'); p.asset = asset; p.width = x.width; p.height = x.height;
        p.x = c.d(3) * a.unit(); p.y = c.d(4) * a.unit();
        p.behind = to == -4 ? !c.given(5) || c.i(5) == 1 : c.i(5) == 1;                    // -4: under the text
        p.page = to == -4 ? std::max(1, placeOf(a, a.selection.caret).page) : to;
        a.document.pictures.push_back(std::move(p));
    });
}
void deletePicture(Ctx& c) { Area& a = c.open(); inPage(c, a, 1); a.change("undo.delete", [&] { a.document.pictures.erase(a.document.pictures.begin() + (c.i(1) - 1)); a.selection.picture.clear(); }); }
void pictureInfoCommand(Ctx& c) {
    Area& a = c.look();
    const PagePicture& p = inPage(c, a, 1);
    auto x = a.document.assets.find(p.asset);
    c.out(2, p.page); c.out(3, std::int32_t(p.behind)); c.out(4, 0); c.out(5, inUnit(a, p.x)); c.out(6, inUnit(a, p.y)); c.out(7, inUnit(a, p.width)); c.out(8, inUnit(a, p.height));
    c.out(9, inUnit(a, x == a.document.assets.end() ? p.width : x->second->width)); c.out(10, inUnit(a, x == a.document.assets.end() ? p.height : x->second->height));
}
void setPictureInfo(Ctx& c) {
    Area& a = c.open();
    PagePicture p = inPage(c, a, 1);
    std::int32_t page = c.i(2), behind = c.i(3);
    require(page > 0 || page == -11 || page == -12 || page == -4, Err::destination);
    require(behind >= -1 && behind <= 1, Err::parameter4);
    if (page != -4) p.page = page;
    if (behind >= 0) p.behind = behind == 1;
    if (c.d(5) != -1) p.x = c.d(5) * a.unit();
    if (c.d(6) != -1) p.y = c.d(6) * a.unit();
    if (c.d(7) != -1) p.width = c.d(7) * a.unit();
    if (c.d(8) != -1) p.height = c.d(8) * a.unit();
    require(p.width > 0 && p.height > 0 && p.width <= 14400 && p.height <= 14400, Err::size);
    require(std::fabs(p.x) <= 14400 && std::fabs(p.y) <= 14400, Err::position);
    a.change("undo.picture", [&] { *a.pagePicture(c.i(1)) = p; });
}
ObjectPtr flowPicture(Area& a) { ObjectPtr o = a.selectedObject(); require(o && o->kind == K::picture, Err::noPicture); return o; }
void pictureSize(Ctx& c) {
    Area& a = c.look();
    // Of several, the last one selected.
    ObjectPtr o;
    Range r = a.range();
    for (const Entry& e : a.flat().entries()) for (std::int32_t i = std::max(0, r.first - e.start); i < e.paragraph->length() && e.start + i < r.last; ++i) if (e.paragraph->text[std::size_t(i)] == kObject) if (auto x = e.paragraph->objectAt(i); x && x->kind == K::picture) o = x;
    require(o != nullptr, Err::noPicture);
    auto x = a.document.assets.find(o->asset);
    bool known = x != a.document.assets.end();
    c.out(1, inUnit(a, o->width)); c.out(2, inUnit(a, o->height)); c.out(3, inUnit(a, known ? x->second->width : o->width)); c.out(4, inUnit(a, known ? x->second->height : o->height));
}
void setPictureSize(Ctx& c) {
    Area& a = c.open();
    Object o = *flowPicture(a);
    double w = c.d(1) * a.unit(), h = c.d(2) * a.unit();
    require(w > 0 && h > 0 && w <= 14400 && h <= 14400, Err::size);
    o.width = w; o.height = h;
    a.change("undo.picture", [&] { replaceObject(a.document, a.selection.story, a.range().first, std::make_shared<const Object>(o)); });
}
void selectedPictureCommand(Ctx& c) {
    Area& a = c.look();
    std::string asset;
    std::int32_t n = a.selectedPicture();
    if (n) { asset = a.pagePicture(n)->asset; c.out(1, n); }
    else if (ObjectPtr o = a.selectedObject(); o && o->kind == K::picture) { asset = o->asset; c.out(1, 0); }
    else { c.out(1, -1); return; }
    if (auto x = a.document.assets.find(asset); x != a.document.assets.end()) c.result(Arg{Picture{x->second->bytes}});
}
void selectPicture(Ctx& c) { Area& a = c.open(); std::string id = inPage(c, a, 1).id; a.selection.picture = id; }

const Command kCommands[] = {
    {"WR GET REFERENCE", getReference}, {"WR INSERT EXPRESSION", insertExpression}, {"WR INSERT FIELD", insertField}, {"WR Insert picture area", insertPictureArea}, {"WR INSERT PAGE NUMBER", insertPageNumber},
    {"WR GET PAGE NUMBER FORMAT", pageNumberFormat}, {"WR INSERT DATE AND TIME", insertDateTime}, {"WR GET DATE AND TIME FORMAT", dateTimeFormat}, {"WR INSERT HTML EXPRESSION", insertHtml}, {"WR Get HTML expression", getHtml},
    {"WR INSERT RTF EXPRESSION", insertRtf}, {"WR Get RTF expression", getRtf}, {"WR INSERT HYPERLINK", insertHyperlink}, {"WR GET HYPERLINK", getHyperlink}, {"WR INSERT PICTURE", insertPicture},
    {"WR DELETE PICTURE IN PAGE", deletePicture}, {"WR GET PICTURE IN PAGE INFO", pictureInfoCommand}, {"WR SET PICTURE IN PAGE INFO", setPictureInfo}, {"WR GET PICTURE SIZE", pictureSize}, {"WR SET PICTURE SIZE", setPictureSize},
    {"WR Get selected picture", selectedPictureCommand}, {"WR SELECT PICTURE IN PAGE", selectPicture}};
}  // namespace
std::span<const Command> objectHandlers() { return kCommands; }
}  // namespace detail
}  // namespace wr
