// writectl: 4D Write documents without 4D.
#include "Files.h"
#include "Version.h"
#include "commands/Commands.h"
#include "core/Json.h"
#include "core/Text.h"
#include "formats/Formats.h"
#include "render/Render.h"
#if defined(WRITE_HAS_UI)
#include "editor/Editor.h"
#endif
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>

using namespace wr;
using Json = json::Value;

namespace {

struct Usage { std::string message; };
struct Failure { int code; std::string message; };

const char* kHelp =
    "writectl - 4D Write documents without 4D\n\n"
    "  writectl version\n"
    "  writectl info INPUT                    what the document holds and what its import lost (JSON)\n"
    "  writectl validate INPUT...             one JSON line for each file\n"
    "  writectl convert INPUT OUTPUT [--page N] [--scale N] [--references]\n"
    "           .4ww .docx .rtf .html .txt .pdf .png .jpg .svg; pictures show one page\n"
    "  writectl run [SCRIPT] [--output FILE] [--root DIR]\n"
    "           WR commands without the area, one JSON array on each line: [\"WR INSERT TEXT\", \"Hello\"]\n\n"
    "  writectl snapshot INPUT OUTPUT.png [--width N] [--height N] [--scale N] [--language en] [--dark]\n"
    "           [--select FIRST,LAST] [--menu NAME] [--panel CODE] [--bare]\n"
    "           the area as it looks in a form; CODE is a command that opens a panel\n\n"
    "- is standard input or output.\n"
    "Exit codes: 0 success, 1 failed, 2 usage, 3 invalid input, 4 file, 70 internal.\n";

struct CliHost final : Host {
    std::filesystem::path root;                   // of a script's relative paths
    std::string interface = "en";
    std::string language() override { return interface; }
    std::string fullPath(const std::string& p) override {
        if (p == "-" || root.empty()) return p;
        auto s = (root / cli::pathOf(p)).u8string();
        return {reinterpret_cast<const char*>(s.data()), s.size()};
    }
    Result<Bytes> readFile(const std::string& p) override {
        return cli::readFile(p);
    }
    Err writeFile(const std::string& p, const Bytes& b) override { return cli::writeFile(p, b); }
    bool fileExists(const std::string& p) override { std::error_code e; return std::filesystem::exists(cli::pathOf(p), e); }
};

std::string lowerExtension(const std::string& path) {
    std::size_t dot = path.find_last_of("./\\");
    std::string e = dot != std::string::npos && path[dot] == '.' ? path.substr(dot) : "";
    for (char& c : e) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return e;
}
Bytes input(const std::string& path) {
    Result<Bytes> r = cli::readFile(path);
    if (!r) throw Failure{4, "cannot read " + path};
    return std::move(r.value);
}
struct Open {
    AreaPtr area = Registry::shared().create(true);
    ~Open() { Registry::shared().remove(area->id); }
};
void load(CliHost& host, Open& o, const std::string& path) {
    std::string text;
    if (Err e = openBytes(host, o.area, input(path), Format::unknown, Origin::user, &text); e != Err::ok) throw Failure{3, path + ": " + errorMessage(e, "en") + (text.empty() ? "" : " (" + text + ")")};
}
Json describe(Open& o) {
    std::lock_guard g(o.area->mutex);
    Json j;
    j.set("characters", double(countOf(*o.area, 0)));
    j.set("words", double(countOf(*o.area, 1)));
    j.set("paragraphs", double(countOf(*o.area, 2)));
    j.set("pages", double(countOf(*o.area, 11)));
    j.set("tables", double(countOf(*o.area, 100)));
    j.set("sections", double(countOf(*o.area, 101)));
    j.set("footnotes", double(countOf(*o.area, 102)));
    j.set("title", o.area->document.info.title);
    j.set("import", o.area->report);
    return j;
}
int info(const std::vector<std::string>& files) {
    if (files.size() != 1) throw Usage{"info takes one file"};
    CliHost host;
    Open o;
    load(host, o, files[0]);
    std::cout << describe(o).dump() << "\n";
    return 0;
}
int validate(const std::vector<std::string>& files) {
    if (files.empty()) throw Usage{"validate takes files"};
    int code = 0;
    for (const std::string& f : files) {
        Json j;
        j.set("file", f);
        try { CliHost host; Open o; load(host, o, f); j.set("valid", true); }
        catch (const Failure& e) { j.set("valid", false); j.set("error", e.message); code = std::max(code, e.code); }
        std::cout << j.dump() << "\n";
    }
    return code;
}
void save(CliHost& host, Open& o, const std::string& path, std::int32_t page, double scale, bool references) {
    std::string e = lowerExtension(path);
    Result<Bytes> r;
    if (e == ".png" || e == ".jpg" || e == ".jpeg" || e == ".svg") {
        LayoutPtr l;
        { std::lock_guard g(o.area->mutex); l = o.area->layout(); }
        if (page < 1 || page > l->pages()) throw Failure{1, "there is no page " + std::to_string(page)};
        r = e == ".png" ? pagePng(*l, page - 1, scale) : e == ".svg" ? pageSvg(*l, page - 1) : pageJpeg(*l, page - 1, scale);
    } else {
        Format f = formatOfExtension(path);
        if (f == Format::unknown || f == Format::doc || f == Format::legacy) throw Usage{"cannot write " + (e.empty() ? path : e)};
        r = exportBytes(host, o.area, f, references);
    }
    if (!r) throw Failure{1, errorMessage(r.error, "en")};
    if (cli::writeFile(path, r.value) != Err::ok) throw Failure{4, "cannot write " + path};
}
Arg argument(const Json& v, Kind kind, CliHost& host) {
    switch (kind) {
        case Kind::integer: case Kind::time: if (!v.isNumber()) break; return {std::int32_t(std::lround(v.number()))};
        case Kind::real: if (!v.isNumber()) break; return {v.number()};
        case Kind::text: if (!v.isString()) break; return {v.string()};
        case Kind::picture: case Kind::blob: {        // a file
            if (!v.isString()) break;
            Bytes b = input(host.fullPath(v.string()));
            if (kind == Kind::blob) return {std::move(b)};
            return {Picture{std::move(b)}};
        }
        default: break;
    }
    throw Failure{3, "a parameter has the wrong type"};
}
Json shown(const Arg& a) {
    if (auto* i = std::get_if<std::int32_t>(&a.v)) return Json(double(*i));
    if (auto* d = std::get_if<double>(&a.v)) return Json(*d);
    if (auto* s = std::get_if<std::string>(&a.v)) return Json(*s);
    if (auto* b = std::get_if<Bytes>(&a.v)) return Json(std::to_string(b->size()) + " bytes");
    if (auto* p = std::get_if<Picture>(&a.v)) return Json(std::to_string(p->bytes.size()) + " bytes");
    return Json();
}
int run(const std::string& script, const std::string& output, const std::string& root) {
    CliHost host;
    host.root = root.empty() ? std::filesystem::path() : cli::pathOf(root);
    Bytes b = input(script);
    std::string text(b.begin(), b.end());
    Open o;
    int number = 0, code = 0;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        at = end + 1;
        ++number;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        auto fail = [&](const std::string& m) { return Failure{3, "line " + std::to_string(number) + ": " + m}; };
        Json j;
        if (!json::parse(line, j) || !j.isArray() || j.items().empty() || !j.items()[0].isString()) throw fail("not a JSON array that starts with a command");
        const auto& items = j.items();
        const CommandInfo* c = findCommand(items[0].string());
        if (!c) throw fail("no command " + items[0].string());
        std::vector<Arg> args;
        std::size_t k = 1;
        for (const ParameterInfo& p : c->parameters) {
            if (std::string_view(p.name) == "area") { args.push_back({o.area->id}); continue; }
            if (p.dir == Dir::out || k >= items.size()) { args.push_back(p.kind == Kind::array ? Arg{TextArray{}} : Arg{}); continue; }
            try { args.push_back(argument(items[k++], p.kind, host)); } catch (const Failure& e) { throw fail(e.message); }
        }
        CallResult r = call(host, c->selector, args);
        Json out;
        out.set("command", c->name);
        if (r.error != Err::ok) { out.set("error", double(int(r.error))); out.set("message", errorMessage(r.error, "en")); code = 1; }
        if (c->returns != Kind::none) out.set("result", shown(r.result));
        for (auto& [i, v] : r.outputs) out.set(c->parameters[std::size_t(i)].name, shown(v));
        std::cout << out.dump() << "\n";
    }
    if (!output.empty()) save(host, o, host.fullPath(output), 1, 1, false);
    return code;
}
#if defined(WRITE_HAS_UI)
// The editor, drawn without 4D: for the pictures of the documentation and to look at a problem.
void snapshot(CliHost& host, Open& o, std::map<std::string, std::string>& options, const std::string& path, double width, double height, double scale, std::int32_t panel) {
    ui::Editor e(o.area);
    if (options.count("--bare")) for (std::int32_t p : {2, 7, 8, 9, 10, 11, 12, 13}) { std::vector<Arg> v{{o.area->id}, {p}, {0.0}}; call(host, findCommand("WR SET DOC PROPERTY")->selector, v); }
    e.setLanguage(host.interface);
    e.setTheme(options.count("--dark") != 0, false);
    e.setViewport(width, height, scale);
    auto send = [&](ui::Input i) { e.handle(i); e.run(host); };
    send({ui::Input::Type::focusIn});
    if (const std::string& s = options["--select"]; !s.empty()) {
        std::size_t comma = s.find(',');
        double a = 0, b = 0;
        if (comma == std::string::npos || !json::parseNumber(s.substr(0, comma), a) || !json::parseNumber(s.substr(comma + 1), b)) throw Usage{"--select takes two positions"};
        std::lock_guard g(o.area->mutex);
        std::int32_t n = o.area->length();
        o.area->select(std::clamp(std::int32_t(a), 0, n), std::clamp(std::int32_t(b), 0, n));
        ++o.area->scrolls;
    }
    if (panel) { { std::lock_guard g(o.area->mutex); requestPanel(*o.area, panel); } e.run(host); }
    if (const std::string& name = options["--menu"]; !name.empty()) {
        bool found = false;
        std::function<void(const ui::Accessible&)> visit = [&](const ui::Accessible& x) {
            if (!found && x.role == ui::Accessible::Role::menu && x.name == name) {
                found = true;
                ui::Input i{ui::Input::Type::mouseDown};
                i.at = {x.rect.x + x.rect.width / 2, x.rect.y + x.rect.height / 2};
                send(i);
                i.type = ui::Input::Type::mouseUp;
                send(i);
            } else for (const auto& c : x.children) visit(c);
        };
        visit(e.accessible());
        if (!found) throw Usage{"no menu " + name};
    }
    int w = int(std::lround(width * scale)), h = int(std::lround(height * scale));
    std::vector<std::uint8_t> bits(std::size_t(w) * std::size_t(h) * 4);
    if (!e.render(bits.data(), w, h, std::size_t(w) * 4)) throw Failure{1, "nothing was drawn"};
    auto png = encodePixels(bits.data(), w, h, std::size_t(w) * 4, scale);
    if (!png) throw Failure{1, errorMessage(png.error, "en")};
    if (cli::writeFile(path, png.value) != Err::ok) throw Failure{4, "cannot write " + path};
}
#endif
int dispatch(std::vector<std::string> a) {
    if (a.empty() || a[0] == "help" || a[0] == "--help" || a[0] == "-h") { std::cout << kHelp; return a.empty() ? 2 : 0; }
    std::string command = a[0];
    std::map<std::string, std::string> options;
    std::vector<std::string> rest;
    for (std::size_t i = 1; i < a.size(); ++i) {
        if (a[i].rfind("--", 0) != 0) { rest.push_back(a[i]); continue; }
        if (a[i] == "--references" || a[i] == "--dark" || a[i] == "--bare") { options[a[i]] = "1"; continue; }
        static const char* const known[] = {"--page", "--scale", "--output", "--root", "--width", "--height", "--language", "--select", "--menu", "--panel"};
        if (std::none_of(std::begin(known), std::end(known), [&](const char* k) { return a[i] == k; })) throw Usage{"unknown option " + a[i]};
        if (i + 1 >= a.size()) throw Usage{a[i] + " takes a value"};
        options[a[i]] = a[i + 1];
        ++i;
    }
    auto number = [&](const char* name, double otherwise, double low, double high) {
        if (!options.count(name)) return otherwise;
        const std::string& s = options[name];
        double v = 0;
        if (!json::parseNumber(s, v) || !(v >= low && v <= high)) throw Usage{std::string(name) + " " + s + " is out of range"};
        return v;
    };
    if (command == "version") { std::cout << "writectl " << kVersion << "\n"; return 0; }
    if (command == "info") return info(rest);
    if (command == "validate") return validate(rest);
    if (command == "convert") {
        if (rest.size() != 2) throw Usage{"convert takes an input and an output"};
        CliHost host;
        Open o;
        load(host, o, rest[0]);
        save(host, o, rest[1], std::int32_t(number("--page", 1, 1, 100000)), number("--scale", 1, 0.1, 10), options.count("--references") != 0);
        return 0;
    }
#if defined(WRITE_HAS_UI)
    if (command == "snapshot") {
        if (rest.size() != 2) throw Usage{"snapshot takes an input and an output"};
        CliHost host;
        if (options.count("--language")) host.interface = options["--language"];
        Open o;
        load(host, o, rest[0]);
        snapshot(host, o, options, rest[1], number("--width", 1000, 50, 4000), number("--height", 700, 50, 4000), number("--scale", 2, 1, 4), std::int32_t(number("--panel", 0, 0, 100000)));
        return 0;
    }
#endif
    if (command == "run") { if (rest.size() > 1) throw Usage{"run takes one script"}; return run(rest.empty() ? "-" : rest[0], options["--output"], options["--root"]); }
    throw Usage{"unknown command " + command};
}

}  // namespace

static int guarded(std::vector<std::string> a) {
    try { cli::binaryStreams(); a.erase(a.begin()); return dispatch(std::move(a)); }
    catch (const Usage& u) { std::cerr << "writectl: " << u.message << "\n"; return 2; }
    catch (const Failure& f) { std::cerr << "writectl: " << f.message << "\n"; return f.code; }
    catch (const std::exception& e) { std::cerr << "writectl: " << e.what() << "\n"; return 70; }
}
#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> a;
    for (int i = 0; i < argc; ++i) a.push_back(toUtf8(std::u16string_view(reinterpret_cast<const char16_t*>(argv[i]))));
    return guarded(a);
}
#else
int main(int argc, char** argv) { return guarded({argv, argv + argc}); }
#endif
