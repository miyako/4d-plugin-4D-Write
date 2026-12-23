// 4D SDK boundary: lifecycle, marshalling, presentation. No word processing here.
// From 4D Draw and 4D Chart, Copyright (c) 2026 Keisuke Miyako (MIT).
#pragma once
#include "commands/Commands.h"
#include "editor/Editor.h"
#include <string_view>

struct PluginBlock;                            // use 4DPluginAPI.h in the implementation

namespace wr::plugin {

void dispatch(std::int32_t selector, PluginBlock* params);   // selectors 2 and up
void areaEvent(PluginBlock* params);                         // selector 1
void start();                                                // on the main thread
void stop();
bool tracing();                                              // WR_TRACE in the environment: events on stderr

struct DrawTarget {
    void* context = nullptr;                      // CGContextRef or HDC, valid in this event only
    Rect area;                                    // points in the port
    double portHeight = 0;
    bool printing = false;
};
double backingScale(const DrawTarget&);
void present(const DrawTarget&, const void* bgra, int width, int height, std::size_t rowBytes);
bool presentPdf(const DrawTarget&, const Bytes& pdf);           // vector printing; false: not on this platform
bool darkMode();
bool highContrast();
void setCursor(const std::string& name);                        // a name from Editor::cursor()
bool mouseButtonDown();
bool rightButtonDown();

class TextInputClient {                           // called by the platform input method
public:
    virtual ~TextInputClient() = default;
    virtual void insertText(std::u16string_view) = 0;
    virtual void setMarkedText(std::u16string_view, std::int32_t caret, Range clause) = 0;      // clause: being converted, or empty
    virtual void unmarkText() = 0;
    virtual void key(ui::Key, std::uint32_t modifiers) = 0;
    virtual std::optional<Rect> caret() = 0;
    virtual std::optional<Rect> composed(std::int32_t at) = 0;                         // a character of the composition, or the caret
    virtual bool vertical() = 0;                  // the text at the caret
    virtual void focusLost() = 0;
    // For screen readers, on the main thread. The rectangles are those of the area.
    virtual ui::Accessible accessible() = 0;
    virtual void press(int id) = 0;
    virtual std::pair<std::u16string, Range> document() = 0;     // the story being edited, and its selection
    virtual void select(Range) = 0;
    virtual std::optional<Rect> rectOf(std::int32_t position) = 0;
    virtual std::optional<std::int32_t> positionAt(Point) = 0;
};
class TextInput {                                 // NSTextInputClient view, or IMM32 subclass
public:
    static std::unique_ptr<TextInput> create();
    virtual ~TextInput() = default;
    virtual bool begin(TextInputClient&, const Rect& areaInWindow) = 0;   // also moves an input that is active
    // The area has the keyboard and takes no text: a menu is open, or the document is locked.
    virtual void rest(TextInputClient&, const Rect&) { if (active()) end(); }
    virtual void end() = 0;                       // restores the host window procedure or responder
    virtual void discard() = 0;                   // the composition: the editor has taken it already
    virtual bool active() const = 0;
    virtual bool ownsFocus() const = 0;
};

struct PrintJob {                                 // for paper; files are written by the core
    PrintSettings settings;
    double paperWidth = 0, paperHeight = 0;       // points
    std::string printer, title;
    bool dialog = false;
};
Result<std::unique_ptr<Printer>> startPrinting(const PrintJob&);
bool runOnMainThread(const std::function<void()>&);   // never call while holding an area lock

Host::Clipboard readClipboard();
void writeClipboard(const Host::Clipboard&);
std::string systemPathOf(const std::string& path);                 // and back: with colons on macOS
std::string nativePath(const std::string& path);                 // a 4D system path as a file-system path
Bytes download(const std::string& url);                          // https, public addresses, 20 MB, 10 seconds; empty otherwise

std::vector<Range> misspelled(const std::u16string&, const std::string& language);
std::vector<std::string> suggestions(const std::string&, const std::string& language);
void learn(const std::string&);

}  // namespace wr::plugin
