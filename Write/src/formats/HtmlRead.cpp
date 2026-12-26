// HTML to a document: lexbor builds the tree, the cascade gives every element its look, and a walk writes paragraphs,
// lists and tables. Nothing active survives (LIM-4), nothing is fetched without ReadOptions::fetch (LIM-5).
#include "Formats.h"
#include "HtmlCss.h"
#include "core/Edit.h"
#include "core/Text.h"
#include "render/Render.h"
#include "typography/Typography.h"
#include <lexbor/dom/dom.h>
#include <lexbor/encoding/encoding.h>
#include <lexbor/html/html.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

namespace wr {
using namespace html;
namespace {

using Node = const lxb_dom_node_t*;
constexpr double kNone = -1e9;                    // not set, "auto"
constexpr int kTables = 8;                        // the layout shows no deeper ones

const char* const kAgent = R"(
html,address,blockquote,body,center,dialog,div,dl,dt,dd,fieldset,figure,figcaption,footer,form,header,hr,legend,main,nav,ol,ul,dir,menu,p,pre,article,aside,section,hgroup,h1,h2,h3,h4,h5,h6,search,details,summary,listing,xmp,plaintext,table,caption{display:block}
li{display:list-item} [hidden]{display:none}
p,dl,blockquote,figure,ul,ol,menu,dir,pre,listing,xmp{margin-top:1em;margin-bottom:1em}
ul,menu,dir{list-style-type:disc} ol{list-style-type:decimal} ul,ol,menu,dir{padding-inline-start:40px}
ul ul,ol ul,ul ol,ol ol{margin-top:0;margin-bottom:0} ul ul,ol ul{list-style-type:circle} ul ul ul,ol ul ul,ul ol ul,ol ol ul{list-style-type:square}
dd{margin-inline-start:40px} blockquote,figure{margin-left:40px;margin-right:40px}
h1{font-size:2em;margin-top:.67em;margin-bottom:.67em} h2{font-size:1.5em;margin-top:.83em;margin-bottom:.83em} h3{font-size:1.17em;margin-top:1em;margin-bottom:1em}
h4{margin-top:1.33em;margin-bottom:1.33em} h5{font-size:.83em;margin-top:1.67em;margin-bottom:1.67em} h6{font-size:.67em;margin-top:2.33em;margin-bottom:2.33em}
h1,h2,h3,h4,h5,h6,b,strong,th{font-weight:bold} i,cite,em,var,dfn,address{font-style:italic}
u,ins{text-decoration:underline} s,strike,del{text-decoration:line-through} big{font-size:larger} small{font-size:smaller}
sub{vertical-align:sub;font-size:smaller} sup{vertical-align:super;font-size:smaller}
code,kbd,samp,tt,pre,listing,xmp,plaintext{font-family:monospace} pre,listing,xmp,plaintext{white-space:pre} nobr{white-space:nowrap}
mark{background-color:yellow;color:black} center,caption{text-align:center} th{text-align:center} td,th{padding:1px;vertical-align:middle} tr{vertical-align:middle}
)";

struct Side { double width = 2.25; int style = 0; Color color{-1, 1, true}; double shown() const { return style ? width : 0; } };       // style: 0 none, 1 solid, 2 dotted, 3 dashed, 4 double
struct Computed {
    // inherited
    std::string family, east, complex, listType = "disc", lang, style;      // style: of characters, in the document
    double size = 12, spacing = 0, alpha = 1, lineValue = 0, textIndent = 0, borderAttribute = 0, cellPadding = kNone, tabSize = 0;
    std::int32_t color = -1, shadowColor = -1;
    int align = 4, line = 0;                      // align: 0 to 3 as in the model, 4 start, 5 end; line: 0 normal, 1 factor, 2 length, 3 exact, 4 at least
    int emphasis = 0, orientation = 0, tate = -1, outline = 0, white = 0;       // white: 0 normal, 1 pre, 2 nowrap, 3 pre-wrap, 4 pre-line
    bool bold = false, italic = false, capitals = false, smallCaps = false, shadow = false, kerning = true, ligatures = true, rtl = false, widows = true, hidden = false, sized = false, hyphens = false, strict = false, hanging = false;
    Writing writing = Writing::horizontal;
    // not inherited in CSS, but what is inside shows them
    int underline = 0, script = 0;
    std::int32_t underlineColor = -1, strikeColor = -1, back = -1, highlight = -1;
    bool strike = false;
    // of this element
    std::string display = "inline", page, position, floating, breakBefore, breakAfter, counterReset, word, wordList;
    std::array<double, 4> margin{}, padding{};    // top, right, bottom, left
    std::array<Side, 4> border;
    std::int32_t fill = -1;
    double width = kNone, height = kNone, widthPart = kNone, rotation = 0, columnGap = kNone;
    int vertical = 0, columns = 1, ruby = 0, tabs = 0;
    bool avoidBreak = false, avoidAfter = false, clip = false, separator = false, relativeSize = false;
    bool block() const { return display != "inline" && display != "inline-block" && display != "contents" && display != "inline-flex" && display.compare(0, 4, "ruby") != 0 && display != "inline-table" && display != "inline-grid"; }
    Computed child() const {
        Computed c = *this;
        static const Computed fresh;
        c.display = fresh.display; c.page.clear(); c.position.clear(); c.floating.clear(); c.breakBefore.clear(); c.breakAfter.clear(); c.counterReset.clear(); c.word.clear(); c.wordList.clear();
        c.margin = c.padding = {}; c.border = fresh.border; c.fill = -1; c.width = c.height = c.widthPart = c.columnGap = kNone; c.rotation = 0; c.vertical = 0; c.columns = 1; c.ruby = c.tabs = 0;
        c.avoidBreak = c.avoidAfter = c.clip = c.separator = c.relativeSize = false;
        return c;
    }
};

struct Box { Props props; bool top = false, bottom = false; Paragraph* last = nullptr; };     // a border or background around paragraphs
struct Item { std::string list; int level = 1; double left = 0, hanging = 0, base = 0; };           // base: added to text-indent, which counts from the text in CSS
struct Flow {                                     // a story, a cell or a footnote while it is written
    std::vector<Block> items;
    double width = 0, left = 0, right = 0, in = 0, out = 0;      // in, out: margins since the last paragraph
    std::shared_ptr<Paragraph> open;
    Paragraph* last = nullptr;
    Box* box = nullptr;
    const Computed* block = nullptr;
    std::string style;                            // of the document, for the next paragraph
    std::optional<Item> item;
    std::vector<std::string> marks;               // bookmarks for the next paragraph
    bool broke = false, body = false;             // broke: a page break waits
    bool newline = false;                         // the waiting space held a line end
    std::optional<Run> space;                     // a collapsed space, kept only when something follows
    Writing writing = Writing::horizontal;
};
struct Place { std::string list; int next = 1; bool started = false, ordered = false; double left = 0; };      // an open ol or ul

class Reader {
public:
    Reader(const ReadOptions& o, Report& r) : o_(o), r_(r) {}
    Loaded read(const Bytes&);
private:
    struct Hook { Reader* reader; lxb_html_tree_t* tree; lxb_html_tokenizer_token_f next; };
    static lxb_html_token_t* token(lxb_html_tokenizer_t*, lxb_html_token_t*, void*);
    void fail(Err e, const char* text) { if (error_ == Err::ok) { error_ = e; text_ = text; } }
    bool stopped() { if (error_ == Err::ok && (++ticks_ & 255) == 0 && o_.stop && o_.stop()) fail(Err::cancelled, ""); return error_ != Err::ok; }
    std::string decode(const Bytes&);
    void survey(Node root);
    Node noteOf(Node a) const;
    Bytes resource(std::string url);

    void styleOf(Node, const Computed& parent, Computed&, double width);
    void apply(Computed&, const Computed& parent, const Declaration&, const Units&);
    void sizeOf(Computed&, const Computed& parent, const Declaration&);
    void family(Computed&, const std::string& list);
    void pageOf(PageSetup&, const std::vector<Declaration>&);
    void documentStyles(const Computed& body);
    Props characters(const Computed&);
    Props paragraph(const Computed&, Writing);

    void visit(Flow&, Node, const Computed& parent, int depth);
    void children(Flow& f, Node n, const Computed& c, int depth) { for (n = n->first_child; n && error_ == Err::ok; n = n->next) visit(f, n, c, depth + 1); }
    void block(Flow&, Node, const Computed&, int depth);
    void begin(Flow&);
    void end(Flow&);
    void empty(Flow& f) { begin(f); end(f); }
    void add(Flow&, std::u16string_view, const Computed&);
    void text(Flow&, std::string_view, const Computed&);
    void object(Flow& f, Object o, const Computed& c) { add(f, std::u16string_view(&kObject, 1), c); f.open->objects.push_back(std::make_shared<const Object>(std::move(o))); }
    void picture(Flow&, Node, const Computed&, const Computed& parent);
    void table(Flow&, Node, const Computed&, int depth);
    void item(Flow&, Node, const Computed&);
    void wordItem(Flow&, Node, const Computed&);
    void ruby(Flow&, Node, const Computed&, int depth);
    void footnote(Flow&, Node a, Node note, const Computed& parent, int depth);
    void section(Flow&, const Computed&);
    bool frame(Flow&, Node, const Computed&, int depth);
    void link(Node);
    void useList(Place&, int level, const ListLevel&);
    ListLevel levelOf(const std::string& type, int level);
    std::string plain(Node, std::size_t limit = std::size_t(-1));

    const ReadOptions& o_;
    Report& r_;
    Document d_;
    Err error_ = Err::ok;
    std::string text_, lang_, base_;
    std::uint64_t ticks_ = 0;
    Sheets sheets_;
    bool own_ = false, word_ = false, noted_ = false, started_ = true;      // own: written by HtmlWrite.cpp; noted: inside a footnote; started: past <!--StartFragment-->
    std::map<std::string, Node, std::less<>> ids_;
    std::set<std::string, std::less<>> wanted_;   // ids that links point to
    std::map<Node, Node> notes_;                  // the content of a footnote and its first mark
    std::map<std::string, std::string> classes_;  // class: style of the document
    std::map<std::string, std::string> wordLists_;
    std::map<std::string, bool> installed_;
    std::map<std::string, int> counts_;           // items at the first level of a list
    std::string lastList_[2];                     // of the first level: bullets, numbers
    std::map<std::string, std::size_t> listAt_;   // index in the document
    List* listOf(const std::string& id) { auto i = listAt_.find(id); return i == listAt_.end() ? nullptr : &d_.lists[i->second]; }
    void addList(List l) { listAt_[l.id] = d_.lists.size(); d_.lists.push_back(std::move(l)); }
    std::vector<Place> places_;
    std::shared_ptr<const Link> link_;
    std::shared_ptr<const Ruby> ruby_;
    std::vector<Section> sections_;
    bool used_ = false, widows_ = true;           // used_: the last section has its page
    int tables_ = 0;
    std::size_t cells_ = 0, attributes_ = 0;
};

std::string_view view(const lexbor_str_t& s) { return {reinterpret_cast<const char*>(s.data), s.data ? s.length : 0}; }
bool blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
bool wide(char16_t c) { return (c >= 0x2E80 && c < 0xA000) || (c >= 0xF900 && c < 0xFB00) || (c >= 0xFF00 && c < 0xFF61) || (c >= 0xD840 && c < 0xD900) || (c >= 0xDC00 && c < 0xE000); }
bool eastAsian(const std::string& f) {
    for (char c : f) if (c & 0x80) return true;
    std::string s = lower(f);
    for (const char* k : {"mincho", "gothic", "hiragino", "meiryo", "osaka", "kozuka", "klee", "cjk", "noto sans jp", "noto serif jp", "biz ud", "yugo", "yumin", "simsun", "simhei", "nsimsun", "fangsong", "kaiti", "yahei", "dengxian", "songti", "heiti", "pingfang", "mingliu", "jhenghei", "batang", "gulim", "dotum", "malgun", "gungsuh", "sd gothic", "myungjo"})
        if (s.find(k) != std::string::npos) return s.find("century") == std::string::npos && s.find("franklin") == std::string::npos;
    return false;
}
bool complexScript(const std::string& f) {
    std::string s = lower(f);
    for (const char* k : {"arabic", "hebrew", "naskh", "geeza", "mangal", "devanagari", "thai", "tahoma pro", "traditional arabic", "david", "miriam", "cordia", "angsana"}) if (s.find(k) != std::string::npos) return true;
    return false;
}
bool any(std::string_view tag, std::initializer_list<const char*> of) { for (const char* t : of) if (tag == t) return true; return false; }

// ---- bytes to a tree --------------------------------------------------------------------------------------------------------

std::string Reader::decode(const Bytes& b) {
    if (b.size() >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF))) return decodeText(b);
    if (b.size() >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) return decodeText(b);
    if (b.size() >= 4 && b[0] == '<' && !b[1] && b[2] && !b[3]) return decodeText(b, Format::text16);
    std::string_view s(reinterpret_cast<const char*>(b.data()), b.size());
    std::string head = lower(s.substr(0, 4096));
    for (std::size_t at = head.find("charset"); at != std::string::npos; at = head.find("charset", at + 7)) {
        std::size_t i = at + 7;
        while (i < head.size() && blank(head[i])) ++i;
        if (i >= head.size() || head[i] != '=') continue;
        for (++i; i < head.size() && (blank(head[i]) || head[i] == '"' || head[i] == '\''); ++i) {}
        std::size_t e = i;
        while (e < head.size() && !blank(head[e]) && !std::strchr("\"'/>;", head[e])) ++e;
        const lxb_encoding_data_t* data = lxb_encoding_data_by_pre_name(reinterpret_cast<const lxb_char_t*>(head.data()) + i, e - i);
        if (!data) continue;
        if (data->encoding == LXB_ENCODING_UTF_8 || data->encoding == LXB_ENCODING_UTF_16LE || data->encoding == LXB_ENCODING_UTF_16BE || data->encoding == LXB_ENCODING_REPLACEMENT || data->encoding == LXB_ENCODING_X_USER_DEFINED) break;
        if (validUtf8(s) && std::any_of(b.begin(), b.end(), [](std::uint8_t c) { return c >= 0xF0; }) && data->encoding == LXB_ENCODING_WINDOWS_1252) break;     // saved again as UTF-8 by another program
        std::string out;
        lxb_encoding_decode_t dec;
        std::vector<lxb_codepoint_t> buffer(4096);
        const lxb_codepoint_t bad[] = {0xFFFD};
        if (lxb_encoding_decode_init(&dec, data, buffer.data(), buffer.size()) != LXB_STATUS_OK || lxb_encoding_decode_replace_set(&dec, bad, 1) != LXB_STATUS_OK) break;
        const lxb_char_t* p = b.data();
        const lxb_char_t* last = p + b.size();
        auto drain = [&] { for (std::size_t k = 0; k < lxb_encoding_decode_buf_used(&dec); ++k) appendUtf8(out, buffer[k] < 0x110000 ? buffer[k] : 0xFFFD); lxb_encoding_decode_buf_used_set(&dec, 0); };
        for (lxb_status_t status = LXB_STATUS_SMALL_BUFFER; status == LXB_STATUS_SMALL_BUFFER;) { const lxb_char_t* was = p; status = data->decode(&dec, &p, last); bool some = lxb_encoding_decode_buf_used(&dec) != 0; drain(); if (p == was && !some) break; }
        lxb_encoding_decode_finish(&dec);
        drain();
        return out;
    }
    if (validUtf8(s)) return std::string(s);
    // Declared or not: a few bad bytes in UTF-8 are damage, many are another character set.
    std::size_t bad = 0, good = 0;
    for (std::size_t i = 0; i < b.size(); ++i) {
        if (b[i] < 0x80) continue;
        std::size_t n = b[i] >= 0xF0 ? 3 : b[i] >= 0xE0 ? 2 : b[i] >= 0xC2 ? 1 : 0, k = 0;
        while (k < n && i + k + 1 < b.size() && (b[i + k + 1] & 0xC0) == 0x80) ++k;
        if (n && k == n) { ++good; i += n; } else ++bad;
    }
    if (good > bad * 4) { r_.add(Report::degraded, "character", int(std::min<std::size_t>(bad, 1 << 30))); return toUtf8(toUtf16(s)); }
    return decodeText(b, Format::text1252);
}
lxb_html_token_t* Reader::token(lxb_html_tokenizer_t* t, lxb_html_token_t* k, void* context) {
    const Hook& hook = *static_cast<Hook*>(context);
    Reader& me = *hook.reader;
    auto refuse = [&]() -> lxb_html_token_t* { t->status = LXB_STATUS_STOP; return nullptr; };
    if (me.stopped()) return refuse();
    // lexbor looks attributes up one by one, and html and body collect those of every such tag: a thousand are enough.
    bool root = k->tag_id == LXB_TAG_HTML || k->tag_id == LXB_TAG_BODY;
    std::size_t n = root ? me.attributes_ : 0;
    for (auto* a = k->attr_first; a; a = a->next) if (++n > 1000) { if (a->prev) { a->prev->next = nullptr; k->attr_last = a->prev; } else k->attr_first = k->attr_last = nullptr; break; }
    if (root) me.attributes_ = n;
    k = hook.next(t, k, hook.tree);
    if (k && hook.tree->open_elements->length > std::size_t(Limits::nesting)) { me.fail(Err::limit, "nesting depth"); return refuse(); }
    return k;
}

// What the whole tree says before any of it is shown: identifiers, footnotes, and what is not let in.
void Reader::survey(Node root) {
    std::vector<Node> marks;
    int scripts = 0, handlers = 0, frames = 0, forms = 0, objects = 0, media = 0, references = 0;
    for (Node n = root; n;) {
        if (stopped()) return;
        std::string_view tag = tagOf(n);
        if (!tag.empty()) {
            if (tag == "script") ++scripts;
            else if (any(tag, {"iframe", "frame", "frameset"})) ++frames;
            else if (any(tag, {"form", "input", "select", "textarea", "button"})) ++forms;
            else if (any(tag, {"object", "embed", "applet"})) ++objects;
            else if (any(tag, {"audio", "video", "canvas"})) ++media;
            else if (tag == "template") r_.add(Report::stripped, "template");
            else if (tag == "meta" && sameName(attribute(n, "http-equiv"), "refresh")) r_.add(Report::stripped, "redirect");
            for (auto* a = reinterpret_cast<const lxb_dom_element_t*>(n)->first_attr; a; a = a->next) {
                std::size_t size = 0;
                auto* s = lxb_dom_attr_local_name(a, &size);
                std::string_view name(reinterpret_cast<const char*>(s), s ? size : 0);
                if (name.size() > 3 && name.compare(0, 2, "on") == 0) ++handlers;
                else if (name == "id" || (name == "name" && tag == "a")) { auto* v = lxb_dom_attr_value(a, &size); if (v && size) ids_.emplace(std::string(reinterpret_cast<const char*>(v), size), n); }
                else if (name == "data-wr-kind" || name == "data-wr-method") ++references;
            }
            if (tag == "a") if (auto h = attribute(n, "href"); h.size() > 1 && h[0] == '#') { wanted_.emplace(h.substr(1)); marks.push_back(n); }
        } else if (n->type == LXB_DOM_NODE_TYPE_COMMENT && view(reinterpret_cast<const lxb_dom_character_data_t*>(n)->data) == "StartFragment") started_ = false;
        if (n->first_child) { n = n->first_child; continue; }
        while (n && n != root && !n->next) n = n->parent;
        n = !n || n == root ? nullptr : n->next;
    }
    for (Node a : marks) if (Node note = noteOf(a)) notes_.emplace(note, a);
    auto tell = [&](int n, const char* kind, Report::Loss l = Report::stripped) { if (n) r_.add(l, kind, n); };
    tell(scripts, "script"); tell(handlers, "eventHandler"); tell(frames, "frame"); tell(forms, "form"); tell(objects, "object"); tell(media, "media"); tell(references, "reference", Report::degraded);
}
// The content of the footnote that a link is the mark of: DPUB roles (ours, Pandoc), Word.
Node Reader::noteOf(Node a) const {
    std::string_view role = attribute(a, "role"), cls = attribute(a, "class"), href = attribute(a, "href");
    bool word = attribute(a, "style").find("mso-footnote-id") != std::string_view::npos || attribute(a, "style").find("mso-endnote-id") != std::string_view::npos;
    if (role != "doc-noteref" && cls.find("footnote-ref") == std::string_view::npos && attribute(a, "epub:type") != "noteref" && !word) return nullptr;
    if (word && href.find("ref") != std::string_view::npos) return nullptr;                   // the way back
    auto i = href.size() > 1 ? ids_.find(href.substr(1)) : ids_.end();
    if (i == ids_.end()) return nullptr;
    Node n = i->second;
    if (word) for (int k = 0; k < 8 && n && attribute(n, "style").find("mso-element:") == std::string_view::npos; ++k) n = n->parent;
    if (!n || !any(tagOf(n), {"li", "div", "p", "aside", "section", "dd", "td"})) return nullptr;
    for (Node k = a; k; k = k->parent) if (k == n) return nullptr;
    return n;
}
std::string Reader::plain(Node root, std::size_t limit) {
    std::string s;
    bool gap = false;
    for (Node n = root; n && s.size() < limit;) {
        bool skip = n != root && any(tagOf(n), {"script", "style", "template", "rt", "rp"});
        if (n->type == LXB_DOM_NODE_TYPE_TEXT) for (char c : view(reinterpret_cast<const lxb_dom_character_data_t*>(n)->data)) { if (blank(c)) gap = true; else { if (gap && !s.empty()) s += ' '; gap = false; s += c; } }
        if (n->first_child && !skip) { n = n->first_child; continue; }
        while (n && n != root && !n->next) n = n->parent;
        n = !n || n == root ? nullptr : n->next;
    }
    return s;
}
// A picture or style sheet: inside a data: address, or from the caller.
Bytes Reader::resource(std::string url) {
    url = trim(url);
    if (sameName(std::string_view(url).substr(0, 5), "data:")) {
        std::size_t comma = url.find(',');
        if (comma == std::string::npos) return {};
        std::string head = lower(std::string_view(url).substr(0, comma)), raw;
        for (std::size_t i = comma + 1; i < url.size(); ++i) {
            auto h = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
            if (url[i] == '%' && i + 2 < url.size() && h(url[i + 1]) >= 0 && h(url[i + 2]) >= 0) { raw += char(h(url[i + 1]) * 16 + h(url[i + 2])); i += 2; } else raw += url[i];
        }
        if (head.find(";base64") == std::string::npos) return {raw.begin(), raw.end()};
        std::string clean;
        for (char c : raw) if (!blank(c)) clean += c == '-' ? '+' : c == '_' ? '/' : c;
        while (clean.size() % 4) clean += '=';
        Bytes b;
        return fromBase64(clean, b) ? b : Bytes{};
    }
    if (url.compare(0, 2, "//") == 0) url = "https:" + url;
    else if (url.find(':') == std::string::npos && lower(base_).compare(0, 8, "https://") == 0) { std::size_t host = base_.find('/', 8), cut = url[0] == '/' ? host : base_.rfind('/'); url = (cut == std::string::npos || cut < 8 ? base_ + (url[0] == '/' ? "" : "/") : base_.substr(0, cut + (url[0] == '/' ? 0 : 1))) + url; }
    Bytes b;
    if (o_.fetch && lower(std::string_view(url).substr(0, 8)) == "https://") b = o_.fetch(url);
    if (b.empty()) r_.add(Report::stripped, "blockedResource");
    return b;
}

// ---- the cascade --------------------------------------------------------------------------------------------------------------

std::array<double, 4> along(Writing w, const std::array<double, 4>& a) {      // top, right, bottom, left of the paper as before, end, after, start of the text
    if (w == Writing::verticalRl) return {a[1], a[2], a[3], a[0]};
    if (w == Writing::verticalLr) return {a[3], a[2], a[1], a[0]};
    return a;
}
int sideOf(std::string_view name, const Computed& c) {                         // "margin-inline-start": which of the four; -1 all
    auto has = [&](const char* s) { return name.find(s) != std::string_view::npos; };
    if (has("-top")) return 0;
    if (has("-right")) return 1;
    if (has("-bottom")) return 2;
    if (has("-left")) return 3;
    bool start = has("-start"), vertical = c.writing != Writing::horizontal;
    if (has("-inline-start") || has("-inline-end")) return vertical ? (start ? 0 : 2) : start != c.rtl ? 3 : 1;
    if (has("-block-start") || has("-block-end")) return !vertical ? (start ? 0 : 2) : start == (c.writing == Writing::verticalRl) ? 1 : 3;
    return -1;
}
void Reader::family(Computed& c, const std::string& list) {
    auto here = [&](const std::string& f) { auto [i, isNew] = installed_.try_emplace(f, false); if (isNew) i->second = fontInstalled(f); return i->second; };
    std::string first, chosen, east, complex;
    for (const std::string& w : words(list, ',')) {
        std::string f = unquoted(w), low = lower(f);
        if (low == "serif" || low == "ui-serif") f = "Times New Roman"; else if (low == "sans-serif" || low == "ui-sans-serif") f = "Arial"; else if (low == "monospace" || low == "ui-monospace") f = "Courier New";
        else if (f.empty() || f[0] == '-' || any(low, {"cursive", "fantasy", "system-ui", "blinkmacsystemfont", "inherit", "initial", "emoji", "math"})) continue;
        if (f[0] == '@') f.erase(0, 1);                            // Windows: turned for vertical text
        if (first.empty()) first = f;
        if (chosen.empty() && here(f)) chosen = f;
        if (east.empty() && eastAsian(f) && (own_ || here(f))) east = f;
        if (complex.empty() && complexScript(f) && (own_ || here(f))) complex = f;
    }
    if (first.empty()) return;
    if (!here(first)) r_.font(first, chosen.empty() ? substituteFor(first) : chosen);
    c.family = own_ || word_ || chosen.empty() ? first : chosen;
    c.east = east == c.family ? "" : east;
    c.complex = complex == c.family ? "" : complex;
}
void Reader::sizeOf(Computed& c, const Computed& parent, const Declaration& d) {
    std::string v = d.low;
    if (d.name == "font") {                                          // the size is the first length, before the family
        std::string found;
        for (const std::string& w : words(d.low)) { std::string s = w.substr(0, w.find('/')); double x = 0; bool named = any(s, {"small", "medium", "large", "x-small", "xx-small", "x-large", "xx-large", "smaller", "larger"}); if (named || (length(s, {}, x) && !(s.find_first_not_of("0123456789") == std::string::npos))) { found = s; break; } }
        if (found.empty()) return;
        v = found;
    }
    static const std::pair<const char*, double> names[] = {{"xx-small", 6.75}, {"x-small", 7.5}, {"small", 9.75}, {"medium", 12}, {"large", 13.5}, {"x-large", 18}, {"xx-large", 24}, {"xxx-large", 36}};
    double x = 0;
    bool relative = false;
    for (auto& [n, s] : names) if (v == n) x = s;
    if (v == "smaller") { x = parent.size / 1.2; relative = true; } else if (v == "larger") { x = parent.size * 1.2; relative = true; }
    else if (v == "inherit" || v == "unset") x = parent.size;
    else if (v == "initial") x = 12;
    else if (!x) { if (!length(v, {parent.size, 12, parent.size}, x)) return; relative = v.back() == '%' || (v.size() > 2 && v.compare(v.size() - 2, 2, "em") == 0 && v.compare(v.size() - std::min<std::size_t>(3, v.size()), 3, "rem") != 0); }
    if (!(x > 0)) { c.hidden = c.hidden || x == 0; return; }         // font-size:0 hides text
    c.size = std::clamp(x, 0.5, 4000.0); c.relativeSize = relative;
    c.sized = true;
}
void Reader::apply(Computed& c, const Computed& parent, const Declaration& d, const Units& u) {
    std::string name = d.name;
    const std::string& v = d.low;
    for (const char* p : {"-webkit-", "-epub-", "-moz-", "-ms-"}) if (name.compare(0, std::strlen(p), p) == 0) name.erase(0, std::strlen(p));
    if (name[0] == '-') return;
    bool reset = v == "inherit" || v == "unset" || v == "initial" || v == "revert", inherit = v == "inherit" || v == "unset" || v == "revert";
    static const Computed fresh;
    const Computed& from = inherit ? parent : fresh;
    double x = 0;
    Color k;
    auto starts = [&](const char* s) { return name.compare(0, std::strlen(s), s) == 0; };
    auto is = [&](const char* s) { return name == s; };
    if (v.find("var(") != std::string::npos || v.find("calc(") != std::string::npos) { r_.add(Report::degraded, "cssFunction"); return; }

    if (starts("mso-")) {
        if (is("mso-fareast-font-family")) { std::string f = c.family; Computed t; family(t, d.value); c.east = t.family == f ? "" : t.family; }
        else if (is("mso-bidi-font-family")) { Computed t; family(t, d.value); c.complex = t.family == c.family ? "" : t.family; }
        else if (is("mso-highlight")) { if (color(v, k)) c.highlight = k.rgb; }
        else if (is("mso-element") || is("mso-break-type")) c.word = v;
        else if (is("mso-list")) c.wordList = v;
        else if (is("mso-tab-count")) { if (number(v.substr(0, v.find(' ')), x)) c.tabs = int(std::clamp(x, 0.0, 50.0)); }
        else if (is("mso-line-height-rule")) { if (c.line == 2) c.line = v == "exactly" ? 3 : 4; }
        else if (is("mso-outline-level")) { if (number(v, x) && x >= 1 && x <= 9) c.outline = int(x); }
        else if (is("mso-hide")) { if (v == "all") c.display = "none"; }
        return;
    }
    if (is("font-family")) { if (reset) { c.family = from.family; c.east = from.east; c.complex = from.complex; } else family(c, d.value); }
    else if (is("font")) {
        c.bold = c.italic = c.smallCaps = false; c.line = 0;
        auto w = words(d.value);
        std::size_t i = 0;
        for (; i < w.size(); ++i) {
            std::string s = lower(w[i]);
            double weight = 0;
            if (s == "italic" || s == "oblique") c.italic = true; else if (s == "bold" || s == "bolder") c.bold = true; else if (s == "small-caps") c.smallCaps = true;
            else if (number(s, weight) && weight >= 1) c.bold = weight >= 600;
            else if (s != "normal") break;
        }
        if (i >= w.size()) return;
        std::string size = w[i++], rest;
        if (std::size_t slash = size.find('/'); slash != std::string::npos) apply(c, parent, {"line-height", size.substr(slash + 1), lower(size.substr(slash + 1)), false}, u);
        for (; i < w.size(); ++i) rest += w[i] + ' ';
        if (!rest.empty()) family(c, rest);
    }
    else if (is("font-weight")) c.bold = reset ? from.bold : v == "bold" || v == "bolder" || (number(v, x) && x >= 600);
    else if (is("font-style")) c.italic = reset ? from.italic : v.compare(0, 6, "italic") == 0 || v.compare(0, 7, "oblique") == 0;
    else if (is("font-variant") || is("font-variant-caps")) c.smallCaps = reset ? from.smallCaps : v.find("small-caps") != std::string::npos;
    else if (is("font-kerning")) c.kerning = v != "none";
    else if (is("font-variant-ligatures")) c.ligatures = v != "none" && v != "no-common-ligatures";
    else if (is("text-transform")) { c.capitals = reset ? from.capitals : v == "uppercase"; if (v == "lowercase" || v == "capitalize") r_.add(Report::degraded, "textTransform"); }
    else if (is("letter-spacing")) { if (reset) c.spacing = from.spacing; else if (v == "normal") c.spacing = 0; else if (length(v, u, x)) c.spacing = x; }
    else if (is("color")) { if (inherit) { c.color = parent.color; c.alpha = parent.alpha; } else if (color(v, k) && !k.current) { c.color = k.rgb; c.alpha = k.alpha; } }
    else if (is("text-decoration") || is("text-decoration-line")) {
        c.underline = parent.underline; c.underlineColor = parent.underlineColor; c.strike = parent.strike; c.strikeColor = parent.strikeColor;
        int style = 1;
        Color line;
        bool colored = false, under = false, through = false;
        for (const std::string& w : words(v)) {
            if (w == "underline") under = true; else if (w == "line-through") through = true; else if (w == "overline" || w == "blink") r_.add(Report::degraded, "textDecoration");
            else if (w == "double") style = 3; else if (w == "dashed" || w == "dotted") style = 4; else if (w == "wavy" ) r_.add(Report::degraded, "textDecoration");
            else if (color(w, line) && !line.current) colored = true;
        }
        if (under) { c.underline = style; c.underlineColor = colored ? line.rgb : -1; }
        if (through) { c.strike = true; c.strikeColor = colored ? line.rgb : -1; }
    }
    else if (is("text-decoration-style")) { if (c.underline) c.underline = v == "double" ? 3 : v == "dashed" || v == "dotted" ? 4 : 1; }
    else if (is("text-decoration-color")) { if (color(v, k) && !k.current) { if (c.underline) c.underlineColor = k.rgb; if (c.strike) c.strikeColor = k.rgb; } }
    else if (is("text-shadow")) { c.shadow = reset ? from.shadow : v != "none"; c.shadowColor = -1; if (c.shadow) for (const std::string& w : words(words(v, ',').empty() ? v : words(v, ',')[0])) if (color(w, k) && !k.current) c.shadowColor = k.rgb; }
    else if (is("text-emphasis") || is("text-emphasis-style")) c.emphasis = reset ? from.emphasis : v == "none" ? 0 : v.find("sesame") != std::string::npos ? 1 : v.find("circle") != std::string::npos ? 3 : 2;
    else if (is("text-orientation")) c.orientation = v == "upright" ? 1 : v.compare(0, 8, "sideways") == 0 ? 2 : 0;
    else if (is("text-combine-upright") || is("text-combine")) c.tate = reset ? from.tate : v == "all" || v == "horizontal" ? 1 : v.compare(0, 6, "digits") == 0 ? 2 : 0;
    else if (is("vertical-align")) {
        if (v == "super" || v == "sub") c.script = v == "super" ? 1 : 2; else if (v == "baseline") c.script = parent.script;
        c.vertical = v == "middle" ? 1 : v == "bottom" ? 2 : v == "inherit" ? parent.vertical : 0;
    }
    else if (is("text-align")) { static const char* names[] = {"left", "center", "right", "justify", "start", "end"}; if (reset) c.align = from.align; for (int i = 0; i < 6; ++i) if (v == names[i]) c.align = i; }
    else if (is("text-indent")) { if (length(v.substr(0, v.find(' ')), u, x)) c.textIndent = x; }
    else if (is("line-height")) {
        if (reset) { c.line = from.line; c.lineValue = from.lineValue; }
        else if (v == "normal") c.line = 0;
        else if (v.compare(0, 4, "max(") == 0) { if (length(v.substr(4, v.find(',') - 4), u, x)) { c.line = 4; c.lineValue = x; } }
        else if (number(v, x)) { if (x > 0) { c.line = 1; c.lineValue = x; } }
        else if (v.back() == '%') { if (number(v.substr(0, v.size() - 1), x) && x > 0) { c.line = 1; c.lineValue = x / 100 * (word_ ? 1.2 : 1); } }      // Word: of its own line
        else if (length(v, u, x) && x > 0) { if (v.size() > 2 && v.compare(v.size() - 2, 2, "em") == 0 && v.find("rem") == std::string::npos) { c.line = 1; c.lineValue = x / u.em; } else { c.line = own_ ? 3 : 2; c.lineValue = x; } }
    }
    else if (is("white-space") || is("white-space-collapse")) c.white = reset ? from.white : v == "pre" ? 1 : v == "nowrap" ? 2 : v == "pre-wrap" || v == "break-spaces" || v == "preserve" ? 3 : v == "pre-line" || v == "preserve-breaks" ? 4 : 0;
    else if (is("direction")) c.rtl = v == "rtl";
    else if (is("visibility")) c.hidden = reset ? from.hidden : v == "hidden" || v == "collapse";
    else if (is("list-style") || is("list-style-type")) {
        if (reset) c.listType = from.listType;
        else for (const std::string& w : words(d.value)) { std::string l = lower(w); if (l == "inside" || l == "outside") continue; if (l.compare(0, 4, "url(") == 0) { r_.add(Report::degraded, "listPicture"); continue; } c.listType = w[0] == '"' || w[0] == '\'' || sheets_.counters.count(w) ? w : l; }
    }
    else if (is("display")) { if (!reset) c.display = v; }
    else if (is("page")) c.page = d.value;
    else if (is("position")) c.position = v;
    else if (is("float")) c.floating = v;
    else if (is("overflow")) c.clip = v == "hidden" || v == "clip";
    else if (is("transform")) { if (std::size_t at = v.find("rotate("); at != std::string::npos) { std::string_view unit; if (number(std::string_view(v).substr(at + 7), x, &unit) && unit.compare(0, 3, "deg") == 0) c.rotation = std::fmod(x, 360); } }
    else if (is("width") || is("height")) { double& to = name == "width" ? c.width : c.height; if (v.back() == '%') { if (name == "width" && number(v.substr(0, v.size() - 1), x) && x > 0) { c.widthPart = std::min(x / 100, 1.0); c.width = kNone; } } else if (length(v, u, x) && x >= 0) to = x; else if (v == "auto") to = c.widthPart = kNone; }
    else if (starts("break-") || starts("page-break-")) {
        if (starts("page-")) name.erase(0, 5);
        bool avoid = v.compare(0, 5, "avoid") == 0, forced = any(v, {"always", "page", "left", "right", "recto", "verso", "column", "all"});
        if (is("break-inside")) c.avoidBreak = avoid; else if (is("break-before")) c.breakBefore = forced ? v : ""; else if (is("break-after")) { c.breakAfter = forced ? v : ""; c.avoidAfter = avoid; }
    }
    else if (is("widows") || is("orphans")) { if (number(v, x)) c.widows = x > 1; }
    else if (is("writing-mode") || is("layout-flow")) {}             // sizeOf's round has done it
    else if (is("columns") || is("column-count")) { for (const std::string& w : words(v)) if (number(w, x) && x >= 1) c.columns = int(std::min(x, 20.0)); }
    else if (is("column-gap") || is("gap")) { if (length(v, u, x)) c.columnGap = x; }
    else if (is("column-rule") || is("column-rule-style")) c.separator = v.find("none") == std::string::npos;
    else if (is("counter-reset")) c.counterReset = v;
    else if (is("tab-size")) { if (length(v, u, x)) c.tabSize = x; }
    else if (is("hyphens")) c.hyphens = v == "auto";
    else if (is("line-break")) c.strict = v == "strict";
    else if (is("hanging-punctuation")) c.hanging = v.find("allow-end") != std::string::npos || v.find("force-end") != std::string::npos;
    else if (is("background") || is("background-color")) {
        if (v.find("url(") != std::string::npos || v.find("gradient(") != std::string::npos) r_.add(Report::stripped, "backgroundPicture");
        c.fill = -1;
        for (const std::string& w : words(v)) if (w != "auto" && w != "initial" && color(w, k) && k.rgb >= 0 && k.alpha > 0) { c.fill = 0; for (int s = 16; s >= 0; s -= 8) c.fill |= std::int32_t(std::lround((k.rgb >> s & 255) * k.alpha + 255 * (1 - k.alpha))) << s; }
    }
    else if (starts("margin") || starts("padding")) {
        auto& to = starts("margin") ? c.margin : c.padding;
        auto one = [&](const std::string& s, int side) { if (side < 0) return; if (s == "auto") to[std::size_t(side)] = kNone; else if (length(s, u, x)) to[std::size_t(side)] = x; else if (s == "inherit") to[std::size_t(side)] = (starts("margin") ? parent.margin : parent.padding)[std::size_t(side)]; };
        auto w = words(v);
        if (w.empty()) return;
        if (int side = sideOf(name, c); side >= 0) { one(w[0], side); return; }
        if (name.find("-inline") != std::string::npos || name.find("-block") != std::string::npos) { one(w[0], sideOf(name + "-start", c)); one(w.back(), sideOf(name + "-end", c)); return; }
        for (std::size_t i = 0; i < 4; ++i) one(w[i < w.size() ? i : i == 3 && w.size() > 1 ? 1 : i >= 2 && w.size() > i - 2 ? i - 2 : 0], int(i));
    }
    else if (starts("border") && !starts("border-collapse") && !starts("border-spacing") && !starts("border-radius") && !starts("border-image")) {
        auto width = [&](const std::string& s, Side& to) { if (s == "thin") to.width = 0.75; else if (s == "medium") to.width = 2.25; else if (s == "thick") to.width = 3.75; else if (length(s, u, x) && x >= 0) to.width = std::min(x, 100.0); else return false; return true; };
        auto style = [&](const std::string& s, Side& to) { static const std::pair<const char*, int> names[] = {{"none", 0}, {"hidden", 0}, {"solid", 1}, {"dotted", 2}, {"dashed", 3}, {"double", 4}, {"groove", 1}, {"ridge", 1}, {"inset", 1}, {"outset", 1}}; for (auto& [n, i] : names) if (s == n) { to.style = i; return true; } return false; };
        auto w = words(v);
        int side = sideOf(name, c), first = side < 0 ? 0 : side, last = side < 0 ? 3 : side;
        int part = name.size() > 6 && name.compare(name.size() - 6, 6, "-width") == 0 ? 1 : name.size() > 6 && name.compare(name.size() - 6, 6, "-style") == 0 ? 2 : name.size() > 6 && name.compare(name.size() - 6, 6, "-color") == 0 ? 3 : 0;
        for (int i = first; i <= last && !w.empty(); ++i) {
            Side& to = c.border[std::size_t(i)];
            if (!part) { to = {}; for (const std::string& s : w) if (!style(s, to) && !width(s, to) && color(s, k)) to.color = k; continue; }
            const std::string& s = w[side >= 0 ? 0 : std::size_t(i) < w.size() ? std::size_t(i) : i == 3 && w.size() > 1 ? 1 : i >= 2 && w.size() > std::size_t(i) - 2 ? std::size_t(i) - 2 : 0];
            if (part == 1) width(s, to); else if (part == 2) style(s, to); else if (color(s, k)) to.color = k;
        }
    }
}
void Reader::styleOf(Node n, const Computed& parent, Computed& c, double width) {
    c = parent.child();
    std::string_view tag = tagOf(n);
    std::vector<Sheets::Hit> hits;
    sheets_.match(n, hits);
    if (sheets_.exhausted()) fail(Err::limit, "style rules");
    std::vector<Declaration> hints, own;
    auto hint = [&](const char* name, std::string value) { if (!value.empty()) { std::string low = lower(value); hints.push_back({name, std::move(value), std::move(low), false}); } };
    for (auto* a = reinterpret_cast<const lxb_dom_element_t*>(n)->first_attr; a; a = a->next) {     // old attributes, as style rules of low rank
        std::size_t size = 0;
        auto* s = lxb_dom_attr_local_name(a, &size);
        std::string name(reinterpret_cast<const char*>(s), s ? size : 0);
        auto* t = lxb_dom_attr_value(a, &size);
        std::string value = trim(std::string_view(reinterpret_cast<const char*>(t), t ? size : 0)), low = value.size() < 200 ? lower(value) : std::string();
        double x = 0;
        bool cell = tag == "td" || tag == "th", box = cell || any(tag, {"table", "tr", "tbody", "thead", "tfoot"});
        if (name == "style") own = declarations(value);
        else if (name == "dir") hint("direction", low);
        else if (name == "lang" || name == "xml:lang") c.lang = value;
        else if (name == "align") { if (tag == "table") { if (low == "center") { hint("margin-left", "auto"); hint("margin-right", "auto"); } else if (low == "right") hint("margin-left", "auto"); } else if (tag != "img") hint("text-align", low == "middle" ? "center" : low); }
        else if (name == "valign" && box) hint("vertical-align", low);
        else if (name == "bgcolor") hint("background-color", low.size() == 6 && low[0] != '#' && low.find_first_not_of("0123456789abcdef") == std::string::npos ? "#" + low : low);
        else if (name == "color" && tag == "font") hint("color", low.size() == 6 && low.find_first_not_of("0123456789abcdef") == std::string::npos ? "#" + low : low);
        else if (name == "text" && tag == "body") hint("color", low);
        else if (name == "face" && tag == "font") hint("font-family", value);
        else if (name == "size" && tag == "font" && number(low, x)) { static const char* sizes[] = {"7.5pt", "7.5pt", "10pt", "12pt", "13.5pt", "18pt", "24pt", "36pt"}; hint("font-size", sizes[std::clamp(int(low[0] == '+' || low[0] == '-' ? 3 + x : x), 1, 7)]); }
        else if ((name == "width" || name == "height") && (box || any(tag, {"img", "col", "svg", "hr"}))) { std::string_view unit; if (number(low, x, &unit)) hint(name.c_str(), unit == "%" ? low : json::formatNumber(x) + "px"); }
        else if (name == "nowrap" && cell) hint("white-space", "nowrap");
        else if (name == "type" && any(tag, {"ol", "ul", "li"})) hint("list-style-type", value == "1" ? "decimal" : value == "a" ? "lower-alpha" : value == "A" ? "upper-alpha" : value == "i" ? "lower-roman" : value == "I" ? "upper-roman" : low);
        else if (name == "border" && tag == "table") { if (!number(low, x)) x = 1; c.borderAttribute = std::clamp(x, 0.0, 50.0); }
        else if (name == "cellpadding" && tag == "table" && number(low, x)) c.cellPadding = std::clamp(x, 0.0, 200.0) * 0.75;
    }
    if (tag == "table" ) c.align = 4;
    if (tag == "td" || tag == "th") { if (parent.borderAttribute > 0) hint("border", "1px solid"); if (parent.cellPadding != kNone) hint("padding", json::formatNumber(parent.cellPadding) + "pt"); }
    if (tag == "a" && !attribute(n, "href").empty()) { char b[16]; std::snprintf(b, sizeof b, "#%06X", unsigned(d_.settings.linkColor)); hint("color", b); hint("text-decoration", "underline"); }
    std::uint32_t order = 0;
    for (const Declaration& d : hints) hits.push_back({Sheets::key(Sheets::hints, 0, ++order, false), &d});
    for (const Declaration& d : own) hits.push_back({Sheets::key(Sheets::inlined, 0, ++order, d.important), &d});
    std::stable_sort(hits.begin(), hits.end(), [](const Sheets::Hit& a, const Sheets::Hit& b) { return a.key < b.key; });
    for (const Sheets::Hit& h : hits) {                               // what the others count with
        const std::string& name = h.d->name;
        if (name == "font" || name == "font-size") sizeOf(c, parent, *h.d);
        else if (name == "direction") c.rtl = h.d->low == "rtl";
        else if (name == "writing-mode" || name == "-webkit-writing-mode" || name == "-epub-writing-mode" || name == "layout-flow") { const std::string& v = h.d->low; c.writing = v == "vertical-lr" || v == "tb-lr" ? Writing::verticalLr : v.compare(0, 8, "vertical") == 0 || v.compare(0, 5, "tb-rl") == 0 || v == "tb" ? Writing::verticalRl : Writing::horizontal; }
    }
    Units u{c.size, 12, width};
    for (const Sheets::Hit& h : hits) if (h.d->name != "font-size") apply(c, parent, *h.d, u);
    if (c.script && !parent.script) { if (c.relativeSize) c.size = parent.size; else if (c.size < parent.size) c.size = std::round(c.size / 0.65 * 2) / 2; }      // the model keeps the full size
    if (tag.size() == 2 && tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6') c.outline = tag[1] - '0';
    else if (attribute(n, "role") == "heading") { double x = 2; number(attribute(n, "aria-level"), x); c.outline = int(std::clamp(x, 1.0, 9.0)); }
    if (c.fill >= 0 && !c.block() && !any(tag, {"td", "th", "tr", "tbody", "thead", "tfoot", "table", "img"})) { if (own_ || c.fill != 0xFFFFFF) (tag == "mark" ? c.highlight : c.back) = c.fill; }
    if (!classes_.empty() && !c.block()) for (const std::string& k : words(attribute(n, "class"))) if (auto i = classes_.find(k); i != classes_.end()) if (auto* s = d_.style(i->second); s && !s->paragraph) c.style = s->id;
}

// ---- looks to properties -------------------------------------------------------------------------------------------------------

double fine(double v) { return std::round(v * 100) / 100; }
Props Reader::characters(const Computed& c) {
    const Props& base = d_.settings.defaults;
    Props p;
    auto put = [&](int id, double v) { if (v != base.get(id)) p.set(id, v); };
    auto name = [&](int id, const std::string& v) { if (!v.empty() && (v != base.text(id) || (id == prop::font && !own_))) p.set(id, v); };
    name(prop::font, c.family); name(prop::fontEast, c.east); name(prop::fontComplex, c.complex);
    if (c.sized && !own_) p.set(prop::size, fine(c.size)); else put(prop::size, fine(c.size));
    put(prop::bold, c.bold); put(prop::italic, c.italic);
    put(prop::shadow, c.shadow); if (c.shadow) put(prop::shadowColor, c.shadowColor);
    put(prop::strike, c.strike); if (c.strike) put(prop::strikeColor, c.strikeColor);
    // Links have a look of their own: only what differs from it is formatting.
    bool under = link_ && c.underline == 1 && c.underlineColor < 0;
    if (!under || c.color != d_.settings.linkColor) { put(prop::color, c.color); if (c.color >= 0 && c.alpha < 1) p.set(prop::colorAlpha, c.alpha); }
    if (!under) { put(prop::underline, c.underline); if (c.underline) put(prop::underlineColor, c.underlineColor); else if (link_) p.set(prop::linkLook, 0); }
    put(prop::script, c.script); put(prop::caps, c.capitals ? 1 : c.smallCaps ? 2 : 0);
    put(prop::backColor, c.back); put(prop::highlight, c.highlight);
    put(prop::spacing, fine(c.spacing)); put(prop::kerning, c.kerning); put(prop::ligatures, c.ligatures);
    put(prop::emphasis, c.emphasis); put(prop::orientation, c.orientation); if (c.tate >= 0) put(prop::tateChuYoko, c.tate);
    if (!c.lang.empty() && !sameName(c.lang, lang_) && c.lang.size() < 36) p.set(prop::languageTag, c.lang);
    if (!c.style.empty()) p.set(prop::style, c.style);
    return p;
}
Props Reader::paragraph(const Computed& c, Writing) {
    const Props& base = d_.settings.defaults;
    Props p;
    auto put = [&](int id, double v) { if (v != base.get(id)) p.set(id, v); };
    put(prop::align, c.align < 4 ? c.align : (c.align == 5) != c.rtl ? 2 : 0);
    if (c.line == 1) { double v = std::round(c.lineValue / 1.2 * 1000) / 1000; if (std::fabs(v - 1) > 0.02) p.set(prop::lineSpacing, std::clamp(v, 0.1, 100.0)); }
    else if (c.line) p.set(prop::lineSpacing, fine(c.lineValue)).set(prop::spacingRule, c.line == 3 ? 2 : 1);
    put(prop::outline, c.outline); put(prop::rtl, c.rtl);
    if (c.widows != widows_) p.set(prop::widow, c.widows);
    if (c.avoidBreak) p.set(prop::keepLines, 1);
    if (c.avoidAfter) p.set(prop::keepNext, 1);
    return p;
}
int borderStyleOf(const Side& s) {                                    // of the twelve; see borderWidth() in layout/Lines.cpp
    if (s.style == 2) return 3;
    if (s.style == 3) return 4;
    if (s.style == 4) return s.width < 3.5 ? 6 : s.width < 4.5 ? 7 : 8;
    return s.width < 0.37 ? 11 : s.width < 0.74 ? 10 : s.width < 1.5 ? 0 : s.width < 2.5 ? 1 : 2;
}
// The border and background of a block. False: it has none that shows.
bool boxOf(const Computed& c, Writing w, bool white, Box& b) {
    std::array<int, 4> at{0, 1, 2, 3};
    if (w == Writing::verticalRl) at = {1, 2, 3, 0}; else if (w == Writing::verticalLr) at = {3, 2, 1, 0};
    const Side* seen = nullptr;
    for (int i : at) if (const Side& s = c.border[std::size_t(i)]; s.shown() > 0 && (!seen || s.width > seen->width)) seen = &s;
    bool filled = c.fill >= 0 && (white || c.fill != 0xFFFFFF);
    if (!seen && !filled) return false;
    if (filled) b.props.set(prop::borderBack, c.fill);
    if (seen) {
        if (int style = borderStyleOf(*seen)) b.props.set(prop::borderStyle, style);
        std::int32_t color = seen->color.current ? c.color : seen->color.rgb;
        if (color >= 0) b.props.set(prop::borderColor, color);
        b.top = c.border[std::size_t(at[0])].shown() > 0; b.bottom = c.border[std::size_t(at[2])].shown() > 0;
        if (c.border[std::size_t(at[1])].shown() > 0) b.props.set(prop::borderRight, 1);
        if (c.border[std::size_t(at[3])].shown() > 0) b.props.set(prop::borderLeft, 1);
    }
    if (double gap = fine(std::max(0.0, std::min({c.padding[0], c.padding[1], c.padding[2], c.padding[3]}))); gap > 0) b.props.set(prop::borderSpace, gap);
    return true;
}
void change(Paragraph* p, int id, double v) { p->props = share(Props(*p->props).set(id, v)); }

// The styles of the document: rules of a class that carry a name, from us or from Word.
void Reader::documentStyles(const Computed& body) {
    for (const Sheets::Named& n : sheets_.named) {
        auto cut = n.name.find('\n'), next = n.name.find('\n', cut + 1);
        std::string tag = n.name.substr(0, cut), cls = n.name.substr(cut + 1, next - cut - 1), name = n.name.substr(next + 1);
        if (classes_.count(cls) || d_.styles.size() > 5000) continue;
        Computed c = body.child();
        std::set<std::string> said;
        for (const Declaration& d : n.body) if (d.name == "font" || d.name == "font-size") sizeOf(c, body, d);
        Units u{c.size, 12, 0};
        for (const Declaration& d : n.body) { said.insert(d.name); if (d.name != "font-size") apply(c, body, d, u); }
        Style s;
        s.paragraph = tag != "span";
        s.props = characters(c);
        if (said.count("font-size")) s.props.set(prop::size, fine(c.size));
        if (said.count("font-family") && !c.family.empty()) s.props.set(prop::font, c.family);
        if (said.count("font-weight")) s.props.set(prop::bold, c.bold);
        if (said.count("font-style")) s.props.set(prop::italic, c.italic);
        if (said.count("color")) s.props.set(prop::color, c.color);
        if (c.fill >= 0 && !s.paragraph) s.props.set(prop::backColor, c.fill);
        if (s.paragraph) {
            s.props.merge(paragraph(c, Writing::horizontal));
            Box b;
            if (boxOf(c, Writing::horizontal, true, b)) { s.props.merge(b.props); if (b.top) s.props.set(prop::borderTop, 1); if (b.bottom) s.props.set(prop::borderBottom, 1); }
            auto put = [&](int id, double v) { if (v != kNone && std::fabs(v) > 0.005) s.props.set(id, fine(v)); };
            put(prop::left, c.margin[3] + c.padding[3] + c.border[3].shown()); put(prop::right, c.margin[1] + c.padding[1] + c.border[1].shown());
            put(prop::spaceBefore, c.margin[0]); put(prop::spaceAfter, c.margin[2]); put(prop::indent, c.textIndent);
            if (!c.breakBefore.empty()) s.props.set(prop::pageBreakBefore, 1);
        }
        for (const Declaration& d : n.body) if (d.name == "--wr-shortcut") s.shortcut = unquoted(d.value);
        s.name = name;
        for (Style& k : d_.styles) if (k.reserved && k.paragraph == s.paragraph && sameName(k.name, name)) { k.props = s.props; k.shortcut = s.shortcut; classes_[cls] = k.id; }
        if (classes_.count(cls)) continue;
        s.id = newId('y');
        classes_[cls] = s.id;
        d_.styles.push_back(std::move(s));
    }
}
void Reader::pageOf(PageSetup& p, const std::vector<Declaration>& rules) {
    Computed c;
    c.margin = {p.top, p.right, p.bottom, p.left};
    double head = kNone, foot = kNone, x = 0;
    for (const Declaration& d : rules) {
        if (d.name == "size") {
            static const std::tuple<const char*, double, double> names[] = {{"a3", 841.89, 1190.55}, {"a4", 595.28, 841.89}, {"a5", 419.53, 595.28}, {"b4", 708.66, 1000.63}, {"b5", 498.9, 708.66}, {"jis-b4", 728.5, 1031.81}, {"jis-b5", 515.91, 728.5}, {"letter", 612, 792}, {"legal", 612, 1008}, {"ledger", 792, 1224}};
            std::vector<double> sizes;
            bool landscape = false, portrait = false;
            for (const std::string& w : words(d.low)) { if (length(w, {}, x) && x >= 20 && x <= 20000) sizes.push_back(x); if (w == "landscape") landscape = true; if (w == "portrait") portrait = true; for (auto& [n, a, b] : names) if (w == n) sizes = {a, b}; }
            if (sizes.size() == 1) sizes.push_back(sizes[0]);
            if (sizes.empty() && (landscape || portrait)) sizes = {p.width, p.height};
            if (sizes.size() >= 2) { p.width = sizes[0]; p.height = sizes[1]; if ((landscape && p.width < p.height) || (portrait && p.width > p.height)) std::swap(p.width, p.height); }
        } else if (d.name.compare(0, 6, "margin") == 0) apply(c, c, d, {12, 12, p.width});
        else if (d.name == "mso-header-margin") { if (length(d.low, {}, x) && x >= 0) head = x; } else if (d.name == "mso-footer-margin") { if (length(d.low, {}, x) && x >= 0) foot = x; }
    }
    auto good = [&](double v, double most, double other) { return v == kNone || v < 0 || v > most ? other : v; };
    p.top = good(c.margin[0], p.height * 0.45, 72); p.right = good(c.margin[1], p.width * 0.45, 72); p.bottom = good(c.margin[2], p.height * 0.45, 72); p.left = good(c.margin[3], p.width * 0.45, 72);
    p.headerTop = head != kNone ? std::min(head, p.top) : std::min(36.0, p.top / 2); p.headerBottom = std::max(p.headerTop, p.top - 8);
    p.footerBottom = foot != kNone ? std::min(foot, p.bottom) : std::min(36.0, p.bottom / 2); p.footerTop = std::max(p.footerBottom, p.bottom - 8);
    p.firstTop = p.top; p.firstBottom = p.bottom; p.firstHeaderTop = p.headerTop; p.firstHeaderBottom = p.headerBottom; p.firstFooterTop = p.footerTop; p.firstFooterBottom = p.footerBottom;
}

// ---- paragraphs ----------------------------------------------------------------------------------------------------------------

void Reader::begin(Flow& f) {
    const Computed& c = *f.block;
    Props p = paragraph(c, f.writing);
    if (!f.style.empty()) p.set(prop::style, f.style);
    double before = own_ ? f.in : f.last ? std::max(0.0, f.in - f.out) : std::max(f.in, f.out);          // margins between paragraphs collapse; those of the model add up
    if (f.last && f.out > 0.005) change(f.last, prop::spaceAfter, fine(f.out));
    if (before > 0.005) p.set(prop::spaceBefore, fine(before));
    f.in = f.out = 0;
    double left = f.left, indent = c.textIndent;
    if (f.item) {
        p.set(prop::listId, f.item->list).set(prop::listLevel, f.item->level);
        indent += f.item->base;
        if (std::fabs(left - f.item->left) > 0.02) p.set(prop::left, fine(left));
        if (std::fabs(indent + f.item->hanging) > 0.02) p.set(prop::indent, fine(indent));
        f.item.reset();
    } else { if (std::fabs(left) > 0.005) p.set(prop::left, fine(left)); if (std::fabs(indent) > 0.005) p.set(prop::indent, fine(indent)); }
    if (std::fabs(f.right) > 0.005) p.set(prop::right, fine(f.right));
    if (f.broke) { p.set(prop::pageBreakBefore, 1); f.broke = false; }
    if (f.box) { p.merge(f.box->props); if (f.box->top && !f.box->last) p.set(prop::borderTop, 1); }
    f.open = std::make_shared<Paragraph>();
    f.open->id = newId('p');
    f.open->props = share(std::move(p));
    for (std::string& m : f.marks) f.open->bookmarks.push_back({newId('b'), std::move(m), 0, 0});
    f.marks.clear();
}
void Reader::end(Flow& f) {
    f.space.reset(); f.newline = false;
    if (!f.open) return;
    Paragraph& p = *f.open;
    if (!p.text.empty() && p.text.back() == kLineBreak) {            // a line end at the end of a block shows no line
        p.text.pop_back();
        if (--p.runs.back().length == 0 && p.runs.size() > 1) p.runs.pop_back();
        for (Bookmark& b : p.bookmarks) { b.first = std::min(b.first, p.length()); b.last = std::min(b.last, p.length()); }
    }
    if (p.runs.empty()) p.runs.push_back({0, share(characters(*f.block)), nullptr, nullptr});
    f.last = &p;
    if (f.box) f.box->last = &p;
    f.items.push_back(ParagraphPtr(std::move(f.open)));
    f.open.reset();
}
void Reader::add(Flow& f, std::u16string_view s, const Computed& c) {
    if (!f.open) begin(f);
    Paragraph& p = *f.open;
    auto put = [&](std::u16string_view t, Run r) {
        if (!p.runs.empty() && p.runs.back().length && p.runs.back().sameLook(r)) p.runs.back().length += r.length; else p.runs.push_back(std::move(r));
        p.text += t;
    };
    if (f.space) { if (s != std::u16string_view(&kLineBreak, 1)) put(u" ", *f.space); f.space.reset(); }
    if (p.text.size() > std::size_t(1) << 30) { fail(Err::limit, "paragraph length"); return; }
    put(s, {std::int32_t(s.size()), share(characters(c)), link_, ruby_});
}
void Reader::text(Flow& f, std::string_view utf8, const Computed& c) {
    if (!started_ || utf8.empty()) return;
    if (c.hidden) { if (std::any_of(utf8.begin(), utf8.end(), [](char x) { return !blank(x); })) r_.add(Report::stripped, "hiddenText"); return; }
    bool spaces = c.white == 1 || c.white == 3, lines = c.white == 1 || c.white >= 3;
    std::u16string out;
    auto flush = [&] { if (!out.empty()) add(f, out, c); out.clear(); };
    auto before = [&]() -> char16_t { return !out.empty() ? out.back() : f.open && !f.open->text.empty() ? f.open->text.back() : kLineBreak; };
    for (char16_t x : toUtf16(utf8)) {
        if (x == u'\r' || x == 0x2028 || x == 0x2029) x = u'\n';
        if (x == u'\n' && lines) { flush(); add(f, u"\n", c); continue; }
        if ((x == u' ' || x == u'\t' || x == u'\n' || x == u'\f') && !spaces) {
            if (f.space) f.newline = f.newline || x == u'\n';
            else if (char16_t b = before(); b != kLineBreak && b != kPageBreak && b != kColumnBreak && b != u' ') { flush(); f.space = Run{1, share(characters(c)), link_, ruby_}; f.newline = x == u'\n'; }
            continue;
        }
        if ((x < 0x20 && x != u'\t') || (x >= 0x7F && x < 0xA0) || x == kObject || x == 0xFFFE || x == 0xFFFF || x == 0xFEFF) continue;
        if (f.space && f.newline && wide(x) && wide(before())) f.space.reset();          // a line end inside Japanese or Chinese text is no space
        out += x;
        if (f.space) flush();
    }
    flush();
}
void Reader::link(Node n) {
    std::string href = trim(attribute(n, "href"));
    if (href.empty()) return;
    std::string scheme;
    for (char ch : href) { if (ch == ':') break; if (std::strchr("/?#", ch)) { scheme.clear(); break; } if (static_cast<unsigned char>(ch) > 0x20) scheme += ch; }
    bool colon = href.find(':') != std::string::npos && !scheme.empty();
    scheme = colon ? lower(scheme) : "";
    if (colon && any(scheme, {"javascript", "vbscript", "livescript", "mocha", "data", "blob", "about", "view-source"})) { r_.add(Report::stripped, "scriptLink"); return; }
    Link l;
    if (href[0] == '#') { if (href.size() < 2) return; l.type = 3; l.target = href.substr(1); if (auto i = ids_.find(l.target); i != ids_.end()) if (auto name = attribute(i->second, "data-wr-bookmark"); own_ && !name.empty()) l.target = name; }
    else if (colon && scheme != "file") l.target = href;
    else if (!colon && !base_.empty()) { std::size_t host = base_.find("//"); host = host == std::string::npos ? host : base_.find('/', host + 2); l.target = href.compare(0, 2, "//") == 0 ? base_.substr(0, base_.find(':') + 1) + href : href[0] == '/' ? base_.substr(0, host) + href : base_.substr(0, host == std::string::npos ? host : base_.rfind('/')) + (host == std::string::npos ? "/" : "/") + href; }
    else { l.type = href.compare(0, 2, "//") == 0 ? 1 : 2; l.target = href; }
    link_ = std::make_shared<const Link>(std::move(l));
}

// ---- elements -------------------------------------------------------------------------------------------------------------------

void Reader::visit(Flow& f, Node n, const Computed& parent, int depth) {
    if (stopped()) return;
    if (depth > Limits::nesting * 2) return fail(Err::limit, "nesting depth");
    if (n->type == LXB_DOM_NODE_TYPE_TEXT || n->type == LXB_DOM_NODE_TYPE_CDATA_SECTION) return text(f, view(reinterpret_cast<const lxb_dom_character_data_t*>(n)->data), parent);
    if (n->type == LXB_DOM_NODE_TYPE_COMMENT) {
        std::string_view s = view(reinterpret_cast<const lxb_dom_character_data_t*>(n)->data);
        if (s == "StartFragment") started_ = true; else if (s == "EndFragment") started_ = false;
        return;
    }
    if (n->type != LXB_DOM_NODE_TYPE_ELEMENT) return;
    std::string_view tag = tagOf(n);
    if (any(tag, {"script", "style", "template", "iframe", "frame", "frameset", "noframes", "object", "embed", "applet", "audio", "video", "canvas", "input", "select", "textarea", "button", "option", "datalist", "progress", "meter", "head", "title", "meta", "link", "base", "xml", "rp", "math", "colgroup", "col", "map", "area", "param", "source", "track"})) {
        if (tag == "math") r_.add(Report::stripped, "formula");
        return;
    }
    if (notes_.count(n)) return;                                      // it stands at its mark
    if (tag == "br" || tag == "hr") {                                // the line above the footnotes; what browsers add to copied text
        std::string_view style = attribute(n->parent, "style");
        if (attribute(n->parent, "role") == "doc-endnotes" || style.find("mso-element:footnote-list") != std::string_view::npos || style.find("mso-element:endnote-list") != std::string_view::npos || attribute(n, "class") == "Apple-interchange-newline") return;
    }
    Computed c;
    styleOf(n, parent, c, f.width - f.left - f.right);
    if (error_ != Err::ok) return;
    if (own_ && (tag == "header" || tag == "footer") && frame(f, n, c, depth)) return;
    if (c.display == "none") { if (!plain(n, 1).empty() && started_) r_.add(Report::stripped, "hiddenText"); return; }
    if (c.word.compare(0, 7, "comment") == 0 || (word_ && attribute(n, "class").find("msocom") != std::string_view::npos)) { r_.add(Report::stripped, "comment"); return; }
    if ((tag == "ins" || tag == "del") && (!attribute(n, "datetime").empty() || !attribute(n, "cite").empty())) r_.add(Report::degraded, "revision");
    if (word_ && c.wordList == "ignore") return;                      // the number Word shows for other programs
    if (c.position == "absolute" || c.position == "fixed" || c.floating == "left" || c.floating == "right") r_.add(Report::degraded, "floating");

    // Places that links lead to.
    std::string mark;
    if (own_) { if (auto name = attribute(n, "data-wr-bookmark"); !name.empty()) mark = name; if (auto e = attribute(n, "data-wr-end"); !e.empty() && f.open) for (Bookmark& b : f.open->bookmarks) if (b.name == e) b.last = f.open->length(); }
    if (std::string id(attribute(n, "id")); mark.empty() && !id.empty() && wanted_.count(id)) mark = id;
    if (std::string_view name = attribute(n, "name"); mark.empty() && tag == "a" && !name.empty() && name.compare(0, 4, "_Toc") != 0) mark = name;
    if (auto i = ids_.find(mark); !mark.empty() && i != ids_.end() && i->second != n && !own_) mark.clear();
    Node note = tag == "a" && !noted_ && !notes_.empty() ? noteOf(n) : nullptr;
    if (note && notes_[note] != n) note = nullptr;
    if (note || noted_ || !started_) mark.clear();
    std::shared_ptr<Paragraph> marked;
    if (!mark.empty()) { if (f.open && !c.block()) { marked = f.open; f.open->bookmarks.push_back({newId('b'), mark, f.open->length(), f.open->length()}); } else f.marks.push_back(mark); }
    std::size_t at = marked ? marked->bookmarks.size() - 1 : 0;

    auto link = link_;
    if (tag == "br") {
        bool page = !c.breakBefore.empty() || !c.breakAfter.empty();
        if (c.word == "section-break") {} else if (!started_) {}
        else if (page && f.open) add(f, std::u16string_view(c.breakBefore == "column" || c.breakAfter == "column" ? &kColumnBreak : &kPageBreak, 1), c);
        else if (page) f.broke = true;
        else add(f, u"\n", c);
    } else if (tag == "span" && !n->first_child && !c.breakAfter.empty()) { add(f, std::u16string_view(c.breakAfter == "column" ? &kColumnBreak : &kPageBreak, 1), c); }
    else if (tag == "wbr") { if (f.open) add(f, u"\u200B", c); }
    else if (tag == "hr") {
        end(f);
        if (!c.breakBefore.empty() || !c.breakAfter.empty()) f.broke = true;
        else if (!noted_ && started_) { Box b, *was = f.box; b.top = true; b.props.set(prop::borderTop, 1).set(prop::borderColor, c.color >= 0 ? c.color : 0x808080); f.box = &b; const Computed* block = f.block; f.block = &c; empty(f); f.box = was; f.block = block; f.last = nullptr; }
    }
    else if (tag == "img" || tag == "svg") { if (started_) picture(f, n, c, parent); }
    else if (tag == "table" && tables_ < kTables && started_) table(f, n, c, depth);
    else if (tag == "ruby") ruby(f, n, c, depth);
    else if (c.tabs) { for (int i = 0; i < c.tabs; ++i) if (started_) add(f, u"\t", c); }
    else if (tag == "a" && !c.block()) {
        std::string_view role = attribute(n, "role"), cls = attribute(n, "class");
        bool back = noted_ && (role == "doc-backlink" || cls.find("footnote-back") != std::string_view::npos || attribute(n, "style").find("mso-footnote-id") != std::string_view::npos || attribute(n, "style").find("mso-endnote-id") != std::string_view::npos);
        if (back) return;
        if (note) return footnote(f, n, note, parent, depth);
        this->link(n);
        children(f, n, c, depth);
    }
    else if (c.block() || tag == "table") { if (tag == "a") this->link(n); block(f, n, c, depth); }
    else if (tag == "q") { text(f, "\xE2\x80\x9C", c); children(f, n, c, depth); text(f, "\xE2\x80\x9D", c); }
    else if (sameName(attribute(n, "class"), "Apple-converted-space")) text(f, " ", c);
    else if (tag == "o:p" && plain(n) == "\xC2\xA0") { if (!f.open && started_) begin(f); }     // Word's empty paragraph
    else children(f, n, c, depth);
    link_ = link;
    if (marked && at < marked->bookmarks.size() && n->first_child) marked->bookmarks[at].last = f.open == marked ? marked->length() : std::int32_t(marked->text.size());
}
void Reader::block(Flow& f, Node n, const Computed& c, int depth) {
    end(f);
    std::string_view tag = tagOf(n);
    if (f.body && !c.page.empty()) section(f, c);
    double left = f.left, right = f.right;
    auto known = [](std::array<double, 4> a) { for (double& x : a) if (x == kNone) x = 0; return a; };
    auto m = along(f.writing, known(c.margin)), p = along(f.writing, known(c.padding)), b = along(f.writing, {c.border[0].shown(), c.border[1].shown(), c.border[2].shown(), c.border[3].shown()});
    auto style = std::exchange(f.style, {});
    auto* block = std::exchange(f.block, &c);
    auto* outer = f.box;
    Box box;
    if (boxOf(c, f.writing, own_, box)) { if (f.box) r_.add(Report::degraded, "nestedBox"); f.box = &box; }
    bool boxed = f.box == &box;
    f.in = own_ ? f.in + m[0] : std::max(f.in, m[0]);
    if (!boxed) f.in += std::max(0.0, p[0]);
    f.left += m[3] + p[3] + b[3]; f.right += m[1] + p[1] + b[1];
    if (!c.breakBefore.empty() && !(f.body && !c.page.empty())) f.broke = true;
    if (c.writing != f.writing) r_.add(Report::degraded, "writingMode");
    for (const std::string& k : words(attribute(n, "class"))) if (auto i = classes_.find(k); i != classes_.end()) if (auto* s = d_.style(i->second); s && s->paragraph) { f.style = s->id; break; }
    if (f.style.empty() && !any(tag, {"p", "li"})) f.style = style;
    bool list = any(tag, {"ul", "ol", "menu", "dir"}), marker = false;
    if (list) {
        if (f.item && started_) empty(f);                            // an item that begins with a list
        Place k;
        k.left = f.left; k.ordered = tag == "ol";
        double x = 0;
        if (number(attribute(n, "start"), x)) { k.next = int(std::clamp(x, -32768.0, 1e6)); k.started = true; }
        places_.push_back(std::move(k));
    } else if (c.display == "list-item") { if (started_) { item(f, n, c); marker = f.item.has_value(); } }
    else if (!c.wordList.empty() && c.wordList != "none") wordItem(f, n, c);
    children(f, n, c, depth);
    end(f);
    if (list) places_.pop_back();
    if (marker && f.item && started_ && error_ == Err::ok) empty(f);
    if (boxed) { if (box.last && box.bottom) change(box.last, prop::borderBottom, 1); if (outer) outer->last = box.last ? box.last : outer->last; }
    if (own_) f.out += m[2];
    else { if (!boxed && p[2] > 0) f.out += p[2] + m[2]; else f.out = std::max(f.out, m[2]); }
    if (!c.breakAfter.empty()) f.broke = true;
    f.left = left; f.right = right; f.style = style; f.block = block; f.box = outer;
}
void Reader::ruby(Flow& f, Node n, const Computed& c, int depth) {
    // Each rt belongs to the text since the one before it. The pieces are read first, so the text can carry its ruby.
    auto was = ruby_;
    std::vector<Node> base;
    auto flush = [&](std::shared_ptr<const Ruby> r) { ruby_ = std::move(r); for (Node k : base) visit(f, k, c, depth + 1); base.clear(); ruby_ = was; };
    std::function<void(Node, int)> walk = [&](Node k, int deep) {
        for (; k; k = k->next) {
            std::string_view tag = tagOf(k);
            if (tag == "rt" || tag == "rtc") {
                auto r = std::make_shared<Ruby>();
                r->text = toUtf16(plain(tag == "rt" ? k : k->first_child ? k->first_child : k, 4096));
                std::string align;
                for (const Declaration& d : declarations(attribute(n, "style"))) if (d.name == "ruby-align") align = d.low;
                r->align = align == "start" || align == "left" ? 2 : align == "right" ? 3 : align == "space-between" || align == "distribute-letter" || align == "distribute-space" ? 1 : 0;
                flush(r->text.empty() ? nullptr : r);
            } else if (tag == "rb" && deep < 4) { for (Node x = k->first_child; x; x = x->next) base.push_back(x); }
            else if (tag != "rp") base.push_back(k);
        }
    };
    if (n->first_child) walk(n->first_child, 0);
    flush(nullptr);
}
void Reader::footnote(Flow& f, Node a, Node note, const Computed& parent, int depth) {
    if (!started_) return;
    Flow g;
    Computed plainLook = parent;
    for (Node k = a; k; k = k->parent) if (tagOf(k) == "body") { Computed root; styleOf(k, Computed(), root, f.width); plainLook = root.child(); }
    plainLook.display = "block";
    g.width = f.width; g.writing = f.writing; g.block = &plainLook;
    auto places = std::exchange(places_, {});
    auto link = std::exchange(link_, nullptr);
    auto rubyWas = std::exchange(ruby_, nullptr);
    noted_ = true;
    children(g, note, plainLook, depth);
    end(g);
    noted_ = false;
    places_ = std::move(places); link_ = link; ruby_ = rubyWas;
    for (std::size_t end : {std::size_t(0), std::size_t(1)}) if (!g.items.empty()) {              // spaces beside the way back
        Block& b = end ? g.items.back() : g.items.front();
        if (b.index() != 0) continue;
        const Paragraph& p = *std::get<ParagraphPtr>(b);
        std::int32_t i = 0, k = p.length();
        auto gap = [&](char16_t x) { return x == u' ' || x == 0xA0; };
        if (end) while (k > 0 && gap(p.text[std::size_t(k - 1)])) --k; else while (i < k && gap(p.text[std::size_t(i)])) ++i;
        if (i || k < p.length()) b = std::make_shared<const Paragraph>(slice(p, i, k));
    }
    if (g.items.empty()) g.items = emptyBlocks().items;
    Object o;
    o.kind = Object::Kind::footnote;
    o.id = newId('o');
    o.note = std::make_shared<const Blocks>(Blocks{std::move(g.items)});
    Computed c = parent;
    c.script = 0;                                                     // the layout raises the mark
    object(f, std::move(o), c);
}

// ---- lists ---------------------------------------------------------------------------------------------------------------------

ListLevel Reader::levelOf(const std::string& type, int level) {
    ListLevel l;
    std::string at = "%" + std::to_string(level), low = lower(type);
    auto number = [&](int format, const char* after = ".") { l.format = format; l.text = toUtf16(at + after); };
    static const std::pair<const char*, const char16_t*> bullets[] = {{"disc", u"\u2022"}, {"circle", u"\u25E6"}, {"square", u"\u25AA"}, {"disclosure-open", u"\u25BE"}, {"disclosure-closed", u"\u25B8"}};
    for (auto& [n, t] : bullets) if (low == n) { l.format = 0; l.text = t; return l; }
    if (type[0] == '"' || type[0] == '\'') { l.format = 0; l.text = toUtf16(trim(unquoted(type))); if (l.text.empty()) l.text = u" "; return l; }
    if (auto i = sheets_.counters.find(type); i != sheets_.counters.end()) {
        std::string prefix, suffix = ". ", system, symbols;
        for (const Declaration& d : i->second) { if (d.name == "prefix") prefix = unquoted(d.value); else if (d.name == "suffix") suffix = unquoted(d.value); else if (d.name == "system") system = d.value; else if (d.name == "symbols") symbols = d.value; }
        if (auto w = words(system); w.size() == 2 && lower(w[0]) == "extends" && !sheets_.counters.count(w[1])) l = levelOf(w[1], level);
        else if (auto s = words(symbols); !s.empty()) { l.format = 0; l.text = toUtf16(trim(prefix + unquoted(s[0]) + suffix)); return l; }
        else number(1);
        while (!suffix.empty() && suffix.back() == ' ') suffix.pop_back();
        std::string clean;
        for (char ch : prefix + at + suffix) clean += ch;
        if (l.format) l.text = toUtf16(clean);
        return l;
    }
    if (low == "lower-alpha" || low == "lower-latin") number(2); else if (low == "upper-alpha" || low == "upper-latin") number(3); else if (low == "lower-roman") number(4); else if (low == "upper-roman") number(5);
    else if (any(low, {"japanese-informal", "japanese-formal", "cjk-ideographic", "cjk-decimal", "trad-chinese-informal", "simp-chinese-informal"})) number(6, "\xE3\x80\x81");
    else { if (low != "decimal") r_.add(Report::degraded, "listNumbering"); number(1); }
    return l;
}
void Reader::useList(Place& k, int level, const ListLevel& v) {
    auto same = [&](const List& l) { if (l.levels.size() < std::size_t(level)) return true; ListLevel a = l.levels[std::size_t(level - 1)]; if (level == 1 || !v.format) a.start = v.start; return a == v; };
    List* old = nullptr;
    std::string from = level > 1 ? places_[std::size_t(level - 2)].list : lastList_[v.format != 0];
    if (level == 1 && !from.empty() && v.format && !(k.started && k.next == counts_[from] + 1)) from.clear();
    if (!from.empty()) old = listOf(from);
    if (old && same(*old)) {
        k.list = from;
        while (old->levels.size() < std::size_t(level)) old->levels.push_back(old->levels.size() + 1 == std::size_t(level) ? v : ListLevel{0, u"\u2022", 1, old->levels.empty() ? 0 : old->levels.back().indent + old->levels.back().hanging, 18});
        return;
    }
    if (d_.lists.size() > 100000) return fail(Err::limit, "lists");
    List l;
    if (old && level > 1) l.levels.assign(old->levels.begin(), old->levels.begin() + (level - 1));
    l.id = k.list = newId('l');
    while (l.levels.size() + 1 < std::size_t(level)) l.levels.push_back({});
    l.levels.push_back(v);
    addList(std::move(l));
    if (level == 1) { lastList_[v.format != 0] = k.list; counts_[k.list] = v.start - 1; }
}
void Reader::item(Flow& f, Node n, const Computed& c) {
    Place loose;
    Place& k = places_.empty() ? loose : places_.back();
    double x = 0;
    bool first = k.list.empty();
    if (number(attribute(n, "value"), x)) { if (!first && int(x) != k.next) r_.add(Report::degraded, "listNumber"); k.next = int(std::clamp(x, -32768.0, 1e6)); k.started = true; }
    int number = k.next++;
    if (c.listType == "none") return;
    int level = std::max(1, int(places_.size()));
    if (level > 9) { level = 9; r_.add(Report::degraded, "listLevel"); }
    ListLevel v = levelOf(c.listType, level);
    double text = own_ ? k.left : f.left, outer = level > 1 ? places_[std::size_t(level - 2)].left : 0;
    v.hanging = fine(own_ ? text - outer : text > outer ? std::min(18.0, text - outer) : 18);
    v.indent = fine(own_ ? outer : std::max(0.0, text - v.hanging));
    if (first) {
        v.start = v.format ? number : 1;
        --k.next;                                                    // useList compares with the number of this item
        useList(k, level, v);
        ++k.next;
        if (error_ != Err::ok) return;
        if (const List* l = listOf(k.list); level > 1 && l && v.format && l->levels[std::size_t(level - 1)].start != number) r_.add(Report::degraded, "listNumber");
    }
    if (level == 1) counts_[k.list] = number;
    const List* l = listOf(k.list);
    if (!l || l->levels.size() < std::size_t(level)) return;
    const ListLevel& a = l->levels[std::size_t(level - 1)];
    f.item = Item{k.list, level, a.indent + a.hanging, a.hanging, -a.hanging};
}
// Word keeps lists in paragraphs: mso-list:"l0 level1 lfo1", and shows the number in a span.
void Reader::wordItem(Flow& f, Node n, const Computed& c) {
    auto w = words(c.wordList);
    if (w.size() < 2 || w[1].compare(0, 5, "level") != 0) return;
    double x = 1;
    number(std::string_view(w[1]).substr(5), x);
    int level = int(std::clamp(x, 1.0, 9.0));
    std::string marker;
    int seen = 0;
    for (Node k = n->first_child; k && seen < 200 && marker.empty(); ++seen) {
        if (std::string s = lower(attribute(k, "style")); s.find("mso-list:ignore") != std::string::npos || s.find("mso-list: ignore") != std::string::npos) { marker = plain(k, 64); break; }
        if (k->first_child) { k = k->first_child; continue; }
        while (k && k != n && !k->next) k = k->parent;
        k = !k || k == n ? nullptr : k->next;
    }
    while (marker.size() > 1 && marker.compare(marker.size() - 2, 2, "\xC2\xA0") == 0) marker.resize(marker.size() - 2);
    marker = trim(marker);
    ListLevel v;
    std::string pattern, core, format;
    std::size_t i = marker.find_first_of("0123456789"), e = i;
    if (i != std::string::npos) { while (e < marker.size() && marker[e] >= '0' && marker[e] <= '9') ++e; v.format = 1; }
    else {
        i = 0;
        while (i < marker.size() && std::strchr("([", marker[i])) ++i;
        e = i;
        while (e < marker.size() && ((marker[e] | 32) >= 'a' && (marker[e] | 32) <= 'z')) ++e;
        core = marker.substr(i, e - i);
        if (core.empty() || e == marker.size()) v.format = 0;       // "o" alone is a bullet in Courier
        else { bool big = core[0] < 'a', roman = core.find_first_not_of("ivxlcdmIVXLCDM") == std::string::npos && (core.size() > 1 || (core[0] | 32) == 'i'); v.format = roman ? (big ? 5 : 4) : big ? 3 : 2; }
    }
    if (v.format) pattern = marker.substr(0, i) + "%" + std::to_string(level) + marker.substr(e);
    else {
        static const std::pair<const char*, const char16_t*> symbols[] = {{"\xC2\xB7", u"\u2022"}, {"o", u"\u25E6"}, {"\xC2\xA7", u"\u25AA"}, {"\xC3\x98", u"\u27A2"}, {"\xC3\xBC", u"\u2713"}, {"", u"\u2022"}};
        v.text = toUtf16(marker);
        for (auto& [a, b] : symbols) if (marker == a) v.text = b;
    }
    if (auto l = sheets_.lists.find(w[0] + ":level" + std::to_string(level)); l != sheets_.lists.end()) for (const Declaration& d : l->second) {
        if (d.name == "mso-level-start-at" && number(d.low, x)) v.start = int(std::clamp(x, 0.0, 32767.0));
        if (d.name == "mso-level-number-format") format = d.low;
        if (d.name == "mso-level-text" && v.format && level > 1) { std::string t = unquoted(d.value), clean; for (char ch : t) if (ch != '\\') clean += ch; if (clean.find('%') != std::string::npos) pattern = clean; }
    }
    if (v.format) { if (format == "alpha-lower") v.format = 2; else if (format == "alpha-upper") v.format = 3; else if (format == "roman-lower") v.format = 4; else if (format == "roman-upper") v.format = 5; v.text = toUtf16(pattern); }
    v.hanging = c.textIndent < 0 ? fine(-c.textIndent) : 18;
    v.indent = fine(f.left - v.hanging);
    std::string& id = wordLists_[w[0] + (w.size() > 2 ? w[2] : "")];
    if (id.empty()) { List l; l.id = id = newId('l'); addList(std::move(l)); }
    {
        List& l = *listOf(id);
        while (l.levels.size() < std::size_t(level)) l.levels.push_back({1, toUtf16("%" + std::to_string(l.levels.size() + 1) + "."), 1, 18.0 * double(l.levels.size()), -1});       // hanging -1: not seen yet
        if (l.levels[std::size_t(level - 1)].hanging < 0) l.levels[std::size_t(level - 1)] = v;
        const ListLevel& a = l.levels[std::size_t(level - 1)];
        f.item = Item{id, level, a.indent + a.hanging, a.hanging, 0};
    }
}

// ---- tables and pictures ----------------------------------------------------------------------------------------------------------

void Reader::table(Flow& f, Node n, const Computed& c, int depth) {
    end(f);
    if (f.item) empty(f);
    struct Spot { Node node; Computed look; std::size_t row, column; std::int32_t across, down; std::int32_t back; };
    struct Line { Node node; Computed look; std::int32_t back; };
    std::vector<Line> head, body, foot;
    std::vector<std::pair<double, double>> columns;                   // points, part of the table
    Table t;
    t.id = newId('t');
    double room = std::max(20.0, f.width - f.left - f.right), whole = c.width != kNone ? c.width : c.widthPart != kNone ? c.widthPart * room : kNone;
    auto columnOf = [&](Node k, const Computed& parent) {
        Computed w;
        styleOf(k, parent, w, room);
        double x = 1;
        number(attribute(k, "span"), x);
        for (int i = 0; i < int(std::clamp(x, 1.0, 1000.0)) && columns.size() <= std::size_t(Limits::columns); ++i) columns.push_back({w.width, w.widthPart});
    };
    bool keep = false;
    auto rowsOf = [&](Node group, const Computed& g, std::vector<Line>& to) {
        for (Node k = group->first_child; k; k = k->next) if (tagOf(k) == "tr") {
            Line l{k, {}, -1};
            styleOf(k, g, l.look, room);
            if (l.look.display == "none") { if (!plain(k, 1).empty()) r_.add(Report::stripped, "hiddenText"); continue; }
            l.back = l.look.fill >= 0 ? l.look.fill : g.fill;
            keep = keep || l.look.avoidBreak;
            to.push_back(std::move(l));
            if (to.size() > std::size_t(Limits::rows)) return fail(Err::limit, "table rows");
        }
    };
    for (Node k = n->first_child; k && error_ == Err::ok; k = k->next) {
        std::string_view tag = tagOf(k);
        if (tag == "caption") { t.title = plain(k); if (!own_ && !t.title.empty()) r_.add(Report::preserved, "tableCaption"); }
        else if (tag == "colgroup") { Computed g; styleOf(k, c, g, room); if (k->first_child) { for (Node x = k->first_child; x; x = x->next) if (tagOf(x) == "col") columnOf(x, g); } else columnOf(k, c); }
        else if (tag == "thead" || tag == "tbody" || tag == "tfoot") { Computed g; styleOf(k, c, g, room); if (g.display == "none") { if (!plain(k, 1).empty()) r_.add(Report::stripped, "hiddenText"); continue; } if (g.fill < 0) g.fill = c.fill; rowsOf(k, g, tag == "thead" ? head : tag == "tfoot" ? foot : body); }
    }
    if (columns.size() > std::size_t(Limits::columns)) return fail(Err::limit, "table columns");
    std::size_t groups[3] = {head.size(), head.size() + body.size(), head.size() + body.size() + foot.size()};
    std::vector<Line> lines = std::move(head);
    for (auto* v : {&body, &foot}) for (Line& l : *v) lines.push_back(std::move(l));
    if (lines.size() > std::size_t(Limits::rows)) return fail(Err::limit, "table rows");
    if (error_ != Err::ok) return;
    if (lines.empty()) return;

    std::vector<Spot> spots;
    std::vector<std::size_t> busy;                                    // per column: the first row that is free again
    std::size_t wide = 1;
    for (std::size_t y = 0; y < lines.size(); ++y) {
        std::size_t x = 0, last = y < groups[0] ? groups[0] : y < groups[1] ? groups[1] : groups[2];
        for (Node k = lines[y].node->first_child; k; k = k->next) {
            if (std::string_view tag = tagOf(k); tag != "td" && tag != "th") continue;
            if (stopped()) return;
            while (x < busy.size() && busy[x] > y) ++x;
            double v = 1;
            Spot s{k, {}, y, x, 1, 1, -1};
            if (number(attribute(k, "colspan"), v)) s.across = std::int32_t(std::clamp(v, 1.0, 1000.0));
            v = 1;
            if (number(attribute(k, "rowspan"), v)) s.down = std::int32_t(std::min(double(last - y), v < 1 ? double(last - y) : v));
            for (std::int32_t i = 1; i < s.across; ++i) if (x + std::size_t(i) < busy.size() && busy[x + std::size_t(i)] > y) s.across = i;
            if (x + std::size_t(s.across) > std::size_t(Limits::columns)) return fail(Err::limit, "table columns");
            styleOf(k, lines[y].look, s.look, room);
            s.back = s.look.fill >= 0 ? s.look.fill : lines[y].back;
            if (busy.size() < x + std::size_t(s.across)) busy.resize(x + std::size_t(s.across), 0);
            for (std::int32_t i = 0; i < s.across; ++i) busy[x + std::size_t(i)] = y + std::size_t(s.down);
            x += std::size_t(s.across);
            wide = std::max(wide, x);
            spots.push_back(std::move(s));
        }
    }
    // Columns that only wide spans reach are no columns.
    std::size_t reached = 1;
    for (const Spot& s : spots) reached = std::max(reached, s.column + 1);
    if (std::size_t declared = own_ ? columns.size() : 0; declared < wide) wide = std::max(reached, std::min(wide, columns.empty() ? reached : std::max(reached, columns.size())));
    cells_ += wide * lines.size();
    if (cells_ > 1'000'000) return fail(Err::limit, "table cells");

    // Widths: what is given, then by the length of the text.
    std::vector<double> width(wide, kNone), natural(wide, 12);
    columns.resize(wide, {kNone, kNone});
    double base = whole != kNone ? whole : room;
    for (std::size_t x = 0; x < wide; ++x) width[x] = columns[x].first != kNone ? columns[x].first : columns[x].second != kNone ? columns[x].second * base : kNone;
    auto spaceOf = [](const Computed& k) { double s = 0; for (std::size_t i : {std::size_t(1), std::size_t(3)}) s += (k.padding[i] == kNone ? 0 : k.padding[i]) + k.border[i].shown() / 2; return s; };
    for (const Spot& s : spots) if (s.across == 1 && s.column < wide) {
        double w = s.look.width != kNone ? s.look.width + spaceOf(s.look) : s.look.widthPart != kNone ? s.look.widthPart * base : kNone;
        if (w != kNone && columns[s.column].first == kNone && columns[s.column].second == kNone) width[s.column] = std::max(width[s.column], w);
        double ems = 0;                                                           // an estimate: layout measures, but later
        for (char16_t u : toUtf16(plain(s.node, 200))) ems += u >= 0x2E80 && !(u >= 0xFF61 && u <= 0xFFDC) ? 1 : (u >= u'0' && u <= u'9') ? 0.62 : 0.54;
        natural[s.column] = std::max(natural[s.column], std::min(400.0, ems * s.look.size * (s.look.bold ? 1.1 : 1) + spaceOf(s.look) + 2));
    }
    double given = 0, wanted = 0;
    for (std::size_t x = 0; x < wide; ++x) (width[x] != kNone ? given : wanted) += width[x] != kNone ? width[x] : natural[x];
    double left = whole != kNone ? std::max(whole - given, wanted > 0 ? 12.0 : 0.0) : std::max(12.0, std::min(wanted, std::max(room - given, 12.0)));
    double total = 0;
    for (std::size_t x = 0; x < wide; ++x) { if (width[x] == kNone) width[x] = natural[x] * left / wanted; total += width[x] = std::max(width[x], 1.0); }
    if (double scale = !own_ && total > room * 1.1 ? room / total : whole != kNone && !own_ && total > 0 && total < whole * 0.98 ? whole / total : 1; scale != 1) for (double& w : width) w *= scale;
    for (double w : width) t.columns.push_back(fine(w));

    t.headerRows = std::int32_t(groups[0]);
    t.splitRows = !keep;
    t.align = c.margin[3] == kNone ? (c.margin[1] == kNone ? 1 : 2) : 0;
    t.description = trim(attribute(n, "title").empty() ? attribute(n, "summary") : attribute(n, "title"));
    if (!t.align) t.indent = fine(f.left + c.margin[3]);
    if (c.border[0].shown() > 0 && !spots.empty() && std::none_of(spots.begin(), spots.end(), [](const Spot& s) { return s.look.border[0].shown() > 0 || s.look.border[2].shown() > 0; })) r_.add(Report::degraded, "tableBorder");
    double gap = std::max({f.in, f.out, c.margin[0]});
    if (f.last && f.out > 0.005) change(f.last, prop::spaceAfter, fine(gap));
    f.in = f.out = 0;
    if (f.broke) { empty(f); }
    for (Line& l : lines) { Row r; r.id = newId('r'); if (l.look.height != kNone && l.look.height > 0) { r.height = fine(l.look.height); r.rule = 1; } r.cells.resize(wide); for (Cell& k : r.cells) { k.id = newId('c'); k.border = 0; k.margins = {0, 0, 0, 0}; } t.rows.push_back(std::move(r)); }
    ++tables_;
    auto places = std::exchange(places_, {});
    std::vector<bool> filled(wide * lines.size());
    for (Spot& s : spots) {
        if (s.column >= wide || error_ != Err::ok) continue;
        Cell& k = t.rows[s.row].cells[s.column];
        filled[s.row * wide + s.column] = true;
        s.across = std::min(s.across, std::int32_t(wide - s.column));
        k.colSpan = s.across; k.rowSpan = std::max(1, s.down); k.vertical = s.look.vertical;
        k.shading = s.back;
        const Side* line = nullptr;
        int sides = 0;
        for (const Side& b : s.look.border) if (b.shown() > 0) { ++sides; if (!line || b.width > line->width) line = &b; }
        if (line) { k.border = fine(line->width); std::int32_t color = line->color.current ? s.look.color : line->color.rgb; k.borderColor = std::max(0, color); }
        if (sides == 1) r_.add(Report::degraded, "cellBorder");
        if (line && line->style > 1) r_.add(Report::degraded, "cellBorderStyle");
        for (std::size_t i = 0; i < 4; ++i) k.margins[i] = s.look.padding[i] == kNone ? 0 : fine(std::clamp(s.look.padding[i], 0.0, 1000.0));
        if (s.down == 1 && s.look.height != kNone && s.look.height > t.rows[s.row].height) { t.rows[s.row].height = fine(s.look.height); t.rows[s.row].rule = 1; }
        Flow g;
        g.writing = f.writing;
        g.block = &s.look;
        for (std::int32_t i = 0; i < s.across; ++i) g.width += t.columns[s.column + std::size_t(i)];
        g.width = std::max(4.0, g.width - k.margins[1] - k.margins[3]);
        children(g, s.node, s.look, depth + 2);
        end(g);
        if (g.last && g.out > 0.005) change(g.last, prop::spaceAfter, fine(g.out));
        if (g.items.empty()) empty(g);
        k.content.items = std::move(g.items);
    }
    places_ = std::move(places);
    --tables_;
    f.items.push_back(std::make_shared<const Table>(std::move(t)));
    f.last = nullptr;
    if (c.margin[2] != kNone) f.out = std::max(0.0, c.margin[2]);
    if (!c.breakAfter.empty()) f.broke = true;
}
void Reader::picture(Flow& f, Node n, const Computed& c, const Computed& parent) {
    AssetPtr a;
    std::string alt = trim(attribute(n, "alt"));
    if (tagOf(n) == "svg") {
        std::string s;
        lxb_html_serialize_tree_cb(const_cast<lxb_dom_node_t*>(n), [](const lxb_char_t* p, std::size_t size, void* to) -> lxb_status_t { static_cast<std::string*>(to)->append(reinterpret_cast<const char*>(p), size); return LXB_STATUS_OK; }, &s);
        if (s.find("xmlns=") == std::string::npos && s.compare(0, 4, "<svg") == 0) s.insert(4, " xmlns=\"http://www.w3.org/2000/svg\"");
        for (std::size_t at = 0; (at = s.find("&nbsp;", at)) != std::string::npos;) s.replace(at, 6, "&#160;");
        a = makeAsset(Bytes(s.begin(), s.end()));
    } else {
        std::string source(attribute(n, "src"));
        if (source.empty()) { if (auto set = attribute(n, "srcset"); !set.empty()) source = set.substr(0, set.find_first_of(" ,")); }
        if (Bytes b = resource(source); !b.empty()) a = makeAsset(std::move(b));
        else { if (!alt.empty()) text(f, alt, c); return; }
    }
    if (!a) { r_.add(Report::stripped, "picture"); if (!alt.empty()) text(f, alt, c); return; }
    Object o;
    o.kind = Object::Kind::picture;
    o.id = newId('o');
    o.alt = alt;
    double wide = a->width * 0.75, high = a->height * 0.75, room = std::max(20.0, f.width - f.left - f.right);
    o.width = c.width != kNone ? c.width : c.widthPart != kNone ? c.widthPart * room : kNone;
    o.height = c.height != kNone && !(c.widthPart != kNone) ? c.height : kNone;
    if (o.width == kNone && o.height == kNone) { o.width = wide; o.height = high; } else if (o.width == kNone) o.width = wide * o.height / high; else if (o.height == kNone) o.height = high * o.width / wide;
    o.width = std::clamp(o.width, 0.0, 1e5); o.height = std::clamp(o.height, 0.0, 1e5);
    if (o.width < 1.6 && o.height < 1.6 && !own_) { r_.add(Report::stripped, "trackingPixel"); return; }
    if (parent.clip && parent.display == "inline-block" && parent.width != kNone && parent.height != kNone && o.width > 0 && o.height > 0) {      // a frame that shows a part
        auto part = [](double v) { return std::clamp(std::round(v * 10000) / 10000, 0.0, 1.0); };
        double top = c.margin[0] == kNone ? 0 : -c.margin[0], start = c.margin[3] == kNone ? 0 : -c.margin[3];
        o.crop = {part(top / o.height), part(1 - (start + parent.width) / o.width), part(1 - (top + parent.height) / o.height), part(start / o.width)};
        o.width = parent.width; o.height = parent.height;
        o.rotation = parent.rotation;
    } else o.rotation = c.rotation;
    if (o.width > room && !own_) { o.height *= room / o.width; o.width = room; }
    o.width = fine(o.width); o.height = fine(o.height);
    o.asset = d_.addAsset(std::move(a));
    object(f, std::move(o), c);
}

// ---- sections ------------------------------------------------------------------------------------------------------------------

void Reader::section(Flow& f, const Computed& c) {
    auto rules = sheets_.pages.find(c.page);
    if (rules == sheets_.pages.end()) return;
    if (used_ || !f.items.empty()) {
        Section next = sections_.front();
        sections_.back().stories[0].items = std::move(f.items);
        f.items.clear(); f.last = nullptr;
        next.id = newId('s');
        next.stories = {}; next.firstNumber.reset();
        next.page = Section{}.page;
        if (sections_.size() >= 10000) return fail(Err::limit, "sections");
        next.start = c.breakBefore.empty() ? (own_ ? 1 : 0) : c.breakBefore == "left" || c.breakBefore == "verso" ? 2 : c.breakBefore == "right" || c.breakBefore == "recto" ? 3 : 0;
        sections_.push_back(std::move(next));
    }
    used_ = true;
    f.broke = false;
    Section& s = sections_.back();
    if (auto all = sheets_.pages.find(""); all != sheets_.pages.end()) pageOf(s.page, all->second);
    pageOf(s.page, rules->second);
    s.columns = std::max(1, c.columns);
    s.columnSpace = c.columnGap != kNone ? fine(c.columnGap) : s.columns > 1 && !own_ ? c.size : 18;
    s.separator = c.separator;
    s.writing = c.writing;
    if (auto w = words(c.counterReset); w.size() == 2 && w[0] == "page") { double x = 0; if (number(w[1], x) && std::fabs(x) < 1e6) s.firstNumber = std::int32_t(x); }
    f.writing = s.writing;
    f.width = (s.writing == Writing::horizontal ? s.page.width - s.page.left - s.page.right : s.page.height - s.page.top - s.page.bottom);
    f.width = std::max(20.0, (f.width - s.columnSpace * (s.columns - 1)) / s.columns);
}
bool Reader::frame(Flow& f, Node n, const Computed& c, int depth) {       // a page header or footer that we wrote
    std::string_view kind = attribute(n, "data-wr-frame");
    if (kind.empty() || !f.body) return false;
    int at = kind == "first" ? frameFirstHeader : kind == "left" ? frameLeftHeader : frameRightHeader;
    if (tagOf(n) == "footer") ++at;
    Section& s = sections_.back();
    if (kind == "first") s.page.differentFirst = true;
    if (kind == "left") s.page.differentSides = true;
    Flow g;
    Computed look = c;
    look.display = "block";
    g.block = &look; g.width = f.width; g.writing = c.writing;
    children(g, n, look, depth);
    end(g);
    if (g.last && g.out > 0.005) change(g.last, prop::spaceAfter, fine(g.out));
    if (error_ == Err::ok) sections_.back().stories[std::size_t(at)].items = std::move(g.items);
    return true;
}

Loaded Reader::read(const Bytes& bytes) {
    Loaded l;
    l.document = Document::blank();
    auto failed = [&](Err e, std::string text) { Loaded x; x.document = Document::blank(); x.error = e; x.text = std::move(text); return x; };
    if (bytes.size() > Limits::total) return failed(Err::limit, "file size");
    std::string html = decode(bytes);
    if (html.compare(0, 8, "Version:") == 0 && html.substr(0, 400).find("StartHTML:") != std::string::npos) { std::size_t at = html.find('<'); html.erase(0, at == std::string::npos ? html.size() : at); }       // the Windows clipboard
    std::unique_ptr<lxb_html_parser_t, decltype(&lxb_html_parser_destroy)> parser(lxb_html_parser_create(), lxb_html_parser_destroy);
    if (!parser || lxb_html_parser_init(parser.get()) != LXB_STATUS_OK) return failed(Err::memory, "");
    parser->dom_opt = LXB_DOM_DOCUMENT_OPT_WO_EVENTS;
    std::unique_ptr<lxb_html_document_t, decltype(&lxb_html_document_destroy)> tree(lxb_html_parse_chunk_begin(parser.get()), lxb_html_document_destroy);
    if (!tree) return failed(Err::memory, "");
    Hook hook{this, parser->tree, parser->tkz->callback_token_done};
    lxb_html_tokenizer_callback_token_done_set(parser->tkz, token, &hook);
    lxb_status_t status = lxb_html_parse_chunk_process(parser.get(), reinterpret_cast<const lxb_char_t*>(html.data()), html.size());
    if (status == LXB_STATUS_OK) status = lxb_html_parse_chunk_end(parser.get());
    if (error_ != Err::ok) return failed(error_, text_);
    if (status != LXB_STATUS_OK) return failed(Err::memory, "");

    Node root = lxb_dom_interface_node(tree.get()), page = nullptr, body = nullptr, head = nullptr;
    for (Node k = root->first_child; k; k = k->next) if (tagOf(k) == "html") page = k;
    for (Node k = page ? page->first_child : nullptr; k; k = k->next) { if (tagOf(k) == "body") body = k; if (tagOf(k) == "head") head = k; }
    d_ = Document::blank();
    d_.settings.language = o_.language;
    survey(root);
    std::string_view start = std::string_view(html).substr(0, 1 << 20);
    word_ = start.find("mso-") != std::string_view::npos;
    sheets_.add(kAgent, Sheets::agent);
    auto sheet = [&](Node k) {
        if (std::string m = lower(attribute(k, "media")); m.find("print") != std::string::npos && m.find("screen") == std::string::npos) return;
        if (tagOf(k) == "style") { std::string css; for (Node t = k->first_child; t; t = t->next) if (t->type == LXB_DOM_NODE_TYPE_TEXT) css += view(reinterpret_cast<const lxb_dom_character_data_t*>(t)->data); sheets_.add(css, Sheets::author); }
        else if (lower(attribute(k, "rel")) == "stylesheet") { Bytes b = resource(std::string(attribute(k, "href"))); if (b.size() < (1u << 24)) sheets_.add(decodeText(b), Sheets::author); }
    };
    for (Node k = head ? head->first_child : nullptr; k; k = k->next) {
        std::string_view tag = tagOf(k);
        if (tag == "title") d_.info.title = plain(k);
        else if (tag == "base" && base_.empty()) base_ = trim(attribute(k, "href"));
        else if (tag == "meta") {
            std::string name = lower(attribute(k, "name")), v(attribute(k, "content"));
            auto part = [&](std::size_t at, std::size_t size) { double x = 0; return v.size() >= at + size && html::number(std::string_view(v).substr(at, size), x) ? int(x) : -1; };
            auto time = [&]() -> double {                            // "2026-01-02T03:04:05"
                int y = part(0, 4), month = part(5, 2), day = part(8, 2);
                if (y < 1 || month < 1 || month > 12 || day < 1) return 0;
                y -= month <= 2;
                int era = y / 400, year = y - era * 400, days = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
                return (era * 146097.0 + year * 365 + year / 4 - year / 100 + days - 719468) * 86400 + std::max(0, part(11, 2)) * 3600 + std::max(0, part(14, 2)) * 60 + std::max(0, part(17, 2));
            };
            if (name == "generator") own_ = v.compare(0, 8, "4D Write") == 0;
            else if (name == "author") d_.info.author = v; else if (name == "description") d_.info.notes = v; else if (name == "dcterms.subject" || (name == "keywords" && d_.info.subject.empty())) d_.info.subject = v;
            else if (name == "dcterms.publisher") d_.info.company = v; else if (name == "dcterms.created") d_.info.created = time(); else if (name == "dcterms.modified") d_.info.modified = time();
        }
    }
    for (Node n = page; n && !stopped();) {                          // sheets also stand in the body
        if (std::string_view tag = tagOf(n); tag == "style" || tag == "link") sheet(n);
        if (n->first_child) { n = n->first_child; continue; }
        while (n && n != page && !n->next) n = n->parent;
        n = !n || n == page ? nullptr : n->next;
    }
    for (std::size_t i = 0; i < sheets_.imports.size(); ++i) r_.add(Report::stripped, "blockedResource");
    if (sheets_.generated) r_.add(Report::stripped, "generatedContent");
    if (sheets_.link >= 0) d_.settings.linkColor = sheets_.link;
    if (sheets_.visited >= 0) d_.settings.visitedColor = sheets_.visited;

    if (page && body && error_ == Err::ok) {
        Computed first, whole, look;
        styleOf(page, first, whole, 451);
        styleOf(body, whole, look, 451);
        if (look.lang.size() > 1) { lang_ = look.lang; if (std::int32_t id = lcidOf(look.lang)) d_.settings.language = id; }
        if (own_) {                                                   // the look of the body is that of new text
            d_.settings.defaults = {};
            Props p = characters(look);
            p.set(prop::size, fine(look.size));
            if (!look.family.empty()) p.set(prop::font, look.family);
            d_.settings.defaults = p;
            d_.settings.hyphenation = look.hyphens; d_.settings.strictKinsoku = look.strict; d_.settings.hanging = look.hanging; d_.settings.widow = widows_ = look.widows;
            if (look.tabSize > 0) d_.settings.defaultTab = fine(look.tabSize);
            if (auto w = words(look.counterReset); w.size() == 2 && w[0] == "page") { double x = 0; if (number(w[1], x) && std::fabs(x) < 1e6) d_.settings.firstPage = std::int32_t(x); }
        }
        if ((look.fill >= 0 ? look.fill : whole.fill) >= 0 && (look.fill >= 0 ? look.fill : whole.fill) != 0xFFFFFF) r_.add(Report::degraded, "pageBackground");
        documentStyles(look);
        Section s;
        s.id = newId('s');
        if (auto all = sheets_.pages.find(""); all != sheets_.pages.end()) pageOf(s.page, all->second);
        s.writing = look.writing;
        Flow f;
        f.body = true;
        f.writing = s.writing;
        f.width = s.writing == Writing::horizontal ? s.page.width - s.page.left - s.page.right : s.page.height - s.page.top - s.page.bottom;
        sections_.push_back(std::move(s));
        look.display = "block"; look.margin = look.padding = {}; look.fill = -1; look.border = Computed().border;
        f.block = &look;
        children(f, body, look, 0);
        end(f);
        if (f.last && f.out > 0.005) change(f.last, prop::spaceAfter, fine(f.out));
        if (!f.marks.empty()) { if (f.last) for (std::string& m : f.marks) f.last->bookmarks.push_back({newId('b'), std::move(m), f.last->length(), f.last->length()}); else r_.add(Report::stripped, "bookmark", int(f.marks.size())); }
        if (f.broke) r_.add(Report::stripped, "pageBreak");
        sections_.back().stories[0].items = std::move(f.items);
        d_.sections.clear();
        for (Section& k : sections_) d_.sections.push_back(std::make_shared<const Section>(std::move(k)));
    }
    if (error_ != Err::ok) return failed(error_, text_);
    for (List& k : d_.lists) for (ListLevel& v : k.levels) if (v.hanging < 0) v.hanging = 18;
    finish(d_);
    l.document = std::move(d_);
    return l;
}
}  // namespace

Loaded readHtml(const Bytes& b, const ReadOptions& o, Report& r) {
    r.source = "HTML";
    return Reader(o, r).read(b);
}
}  // namespace wr
