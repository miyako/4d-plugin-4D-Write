// The WR language on the core, without the 4D SDK. The plug-in, the editor and writectl all call this.
#pragma once
#include "Area.h"
#include "render/Render.h"
#include <span>

namespace wr {

enum class Kind : std::uint8_t { none, integer, text, real, date, time, picture, blob, array, pointer, object };       // object: only as a result, as JSON
enum class Dir : std::uint8_t { in, out, inout };
struct Date { std::int32_t year = 0, month = 0, day = 0; };
struct TextArray { std::vector<std::string> items; bool text = true; };                // text: the variable holds texts
struct Integers2D { std::vector<std::vector<std::int32_t>> rows; };                    // with elements 0
struct Pointer { std::string variable; };
struct Picture { Bytes bytes; };
struct Arg { std::variant<std::monostate, std::int32_t, double, std::string, Date, Bytes, Picture, TextArray, Integers2D, Pointer> v; };    // a time is an integer: seconds

struct ParameterInfo { const char* name; Kind kind; Dir dir; bool optional; };
struct CommandInfo { int selector; const char* name; Kind returns; std::vector<ParameterInfo> parameters; };
const std::vector<CommandInfo>& commandTable();   // by selector, from 2
const CommandInfo* findCommand(std::string_view name);

enum Modifier : std::int32_t { withShift = 1, withAlt = 2, withCommand = 4, withControl = 8 };          // command: Ctrl on Windows
struct FieldInfo { std::string table, field; enum class Type { text, number, date, time, boolean, picture, blob, object, other } type = Type::other; };
struct Shown { std::string text; Bytes picture; };                                     // the value of a reference, formatted

class Printer {                                   // takes documents one after the other
public:
    virtual ~Printer() = default;
    virtual Err add(const LayoutPtr&) = 0;
    virtual Err finish() = 0;
};

// Everything the commands need from their host. The defaults are those of a host without a database or a screen.
class Host {
public:
    virtual ~Host() = default;
    virtual std::int32_t process() { return 1; }
    virtual bool cooperative() { return true; }
    virtual bool interactive() { return false; }                                       // may show dialogs
    virtual std::string language() { return "en"; }

    // Calls a project method. result receives what it returns. False: no such method.
    virtual bool callMethod(const std::string&, const std::vector<Arg>&, std::int32_t* result = nullptr) { (void)result; return false; }
    virtual Result<Shown> compute(const Object&) { return {{}, Err::expression}; }     // a field, an expression, a date
    virtual bool validExpression(const std::string&) { return true; }                  // without running it
    virtual Result<FieldInfo> fieldInfo(std::int32_t table, std::int32_t field) { (void)table; (void)field; return {{}, Err::field}; }
    virtual std::pair<std::int32_t, std::int32_t> findField(const std::string& table, const std::string& field) { (void)table; (void)field; return {0, 0}; }
    virtual std::int32_t tableCount() { return 0; }
    // Loads each record of the current selection in turn; afterwards all is as it was. False from fn stops.
    virtual Err eachRecord(std::int32_t table, const std::function<bool(std::int32_t index, std::int32_t count)>& fn) { (void)table; (void)fn; return Err::field; }
    virtual Bytes readField(std::int32_t table, std::int32_t field) { (void)table; (void)field; return {}; }

    virtual Result<Bytes> readFile(const std::string&) { return {{}, Err::notFound}; }
    virtual Err writeFile(const std::string&, const Bytes&) { return Err::notSaved; }  // atomic
    virtual bool fileExists(const std::string&) { return false; }
    virtual std::string systemPath(const std::string& path) { return path; }           // a full path as 4D's own commands take it
    virtual std::string fullPath(const std::string& path) { return path; }             // a bare name is in the folder of the structure file
    // Templates by a bare name (SAV-1): on the server when there is one and it is asked for, otherwise beside the structure file here.
    virtual Result<Bytes> readTemplate(const std::string& name, bool onServer) { (void)onServer; std::string p = fullPath(name); return fileExists(p) ? readFile(p) : Result<Bytes>{{}, Err::notFound}; }
    virtual Err writeTemplate(const std::string& name, const Bytes& b, bool onServer) { (void)onServer; return writeFile(fullPath(name), b); }
    virtual std::function<bool(const std::uint8_t*, std::size_t)> openFile(const std::string&) { return {}; }          // to write piece by piece
    virtual Result<std::string> chooseFile(bool save, const std::string& suggestion, Format&) { (void)save; (void)suggestion; return {{}, Err::unavailable}; }
    virtual void setOk(bool) {}
    virtual Bytes fetch(const std::string& url) { (void)url; return {}; }              // https, public addresses only
    virtual void openUrl(const std::string&) {}

    virtual void alert(const std::string&) {}
    virtual bool confirm(const std::string& message, const std::string& ok, const std::string& cancel) { (void)message; (void)ok; (void)cancel; return false; }
    virtual void beep() {}
    struct Clipboard { Bytes fragment, picture; std::string rtf, html, text; };
    virtual Clipboard readClipboard() { return clip_; }
    virtual void writeClipboard(const Clipboard& c) { clip_ = c; }

    virtual Result<std::unique_ptr<Printer>> openPrinter(PrintSettings&, double paperWidth, double paperHeight, const std::string& title, bool dialog) { (void)paperWidth; (void)paperHeight; (void)title; (void)dialog; return {nullptr, Err::noPrinter}; }
    virtual Err pageSetup(PrintSettings&, double& width, double& height) { (void)width; (void)height; return Err::unavailable; }
    struct Paper { std::string name; double width = 0, height = 0; std::array<double, 4> dead{}; };
    virtual std::vector<Paper> papers();                                               // of the current printer
    virtual std::string printer() { return ""; }

    virtual void redraw(const Area&) {}
    virtual Err fullWindow(const AreaPtr&) { return Err::unavailable; }
    virtual void saveInField(const AreaPtr&) {}                                        // of the form
    // Spelling. Empty: nothing is wrong, or there is no dictionary.
    virtual std::vector<Range> misspelled(const std::u16string&, const std::string& language) { (void)language; return {}; }
    virtual std::vector<std::string> suggestions(const std::string&, const std::string& language) { (void)language; return {}; }
    virtual void learn(const std::string&) {}
private:
    Clipboard clip_;
};

struct CallResult { Err error = Err::ok; Arg result; std::vector<std::pair<int, Arg>> outputs; };
// The single entry point. args are 0-based, outputs carry the 0-based index. Records the error; never throws.
CallResult call(Host&, int selector, std::span<const Arg> args);
std::string errorMessage(Err, const std::string& language);
void reportError(Host&, const AreaPtr&, Err, const std::string& text = {});            // of an operation in the interface

// ---- used by the editor and the plug-in too. No lock may be held -------------------------------------------------------------

// Event codes and $6. True: the method returned 1. info is what WR Get event info returns.
bool fire(Host&, const AreaPtr&, std::int32_t event, std::int32_t detail = 0, std::int32_t modifiers = 0, json::Value info = {});
bool hasMethod(const AreaPtr&, std::int32_t event);
json::Value eventInfo(const char* event, const char* target = "text", std::int32_t position = 0, std::int32_t modifiers = 0);

Err openBytes(Host&, const AreaPtr&, const Bytes&, Format forced, Origin, std::string* text = nullptr);        // replaces the document
Err openFile(Host&, const AreaPtr&, const std::string& path, Format forced, Origin);
Err saveFile(Host&, const AreaPtr&, std::string& path, Format);                         // path: as given, then as written
Result<Bytes> exportBytes(Host&, const AreaPtr&, Format, bool references = false);
Bytes areaBytes(Area&, bool preview);             // the native document with the view's settings; locked
bool saveChanges(Host&, const AreaPtr&);          // asks when there are changes. False: the user cancelled
bool mayRun(const Area&);                         // expressions and method links (15.4); locked

enum class Which { all, fields, dates };
Err computeReferences(Host&, const AreaPtr&, const std::string& onlyId = {});
Err computeDocument(Host&, const AreaPtr&, Document&, bool expressions, const std::string& onlyId = {}, json::Value* problems = nullptr);
Err freezeReferences(const AreaPtr&, bool all);
std::unique_ptr<Printer> filePrinter(std::function<bool(const std::uint8_t*, std::size_t)> file, const PrintSettings&);             // PDF
Err printArea(Host&, const AreaPtr&, bool references, std::int32_t copies, bool dialog);
Err printMerge(Host&, const AreaPtr&, std::int32_t table, bool dialog);
json::Value validateReferences(Host&, const AreaPtr&);
Err followLink(Host&, const AreaPtr&, const Link&, const std::string& label);

Err copySelection(Host&, const AreaPtr&, bool cut);
Err paste(Host&, const AreaPtr&, int kind = 0);   // 0 the best there is, 1 text, 2 HTML, 3 RTF, 4 picture
Err insertBytes(Host&, const AreaPtr&, const Bytes&, Format, Origin);                   // at the caret, as one step
Err insertPictureBytes(const AreaPtr&, const Bytes&, bool inPage = false);

// The commands of menus and toolbars.
struct CommandState { bool known = false, enabled = false; std::int32_t applied = 0; std::string value; };
CommandState commandState(Host&, Area&, std::int32_t command);                          // locked
std::string commandName(const std::string& language, std::int32_t command);
const std::vector<std::int32_t>& allCommands();
bool opensPanel(std::int32_t command);
Err runCommand(Host&, const AreaPtr&, std::int32_t command, std::int32_t* panel = nullptr);       // panel: receives a command that opens one
Err userCommand(Host&, const AreaPtr&, std::int32_t command, std::int32_t* panel);      // WR ON COMMAND and locks first
void requestPanel(Area&, std::int32_t command);   // the editor takes it with takePanel
std::int32_t takePanel(Area&);
std::string interfaceLanguage(Host&, const Area&);

// Replaces: from the selection, or from the start when all. Returns how many.
std::int32_t replaceText(Area&, const Search&, bool all);
bool findNext(Area&, const Search&);
struct Place { std::int32_t page = 0, column = 0, line = 0, position = 0; };           // from 1; page: its number
Place placeOf(Area&, std::int32_t position, bool lineEnd = false);

}  // namespace wr
