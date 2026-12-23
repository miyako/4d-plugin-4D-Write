// Interactive presentation of one area. What the user does goes through the commands layer; the editor
// owns no document state.
#pragma once
#include "commands/Commands.h"

namespace wr::ui {

enum Modifier : std::uint32_t { command = 1, shift = 2, option = 4, control = 8, logical = 16 };      // command: Ctrl on Windows. logical: left is back in the text, whatever its direction
enum class Convention { mac, windows };
Convention& convention();                         // of the keyboard: that of the system. Tests set the other one
std::int32_t shortcutCommand(char16_t, std::uint32_t modifiers);
std::string shortcutText(std::int32_t command);          // as menus show it
inline std::uint32_t copyModifier() { return convention() == Convention::mac ? option : command; }      // a drag copies
enum class Key { none, backspace, del, left, right, up, down, home, end, pageUp, pageDown, enter, keypadEnter, escape, tab, function };

struct Input {
    enum class Type { mouseDown, mouseUp, mouseMove, wheel, magnify, text, key, marked, focusIn, focusOut } type;
    Point at{};                                   // area-local points
    double dx = 0, dy = 0;                        // wheel: points; magnify: dy is the factor
    int clicks = 1;
    bool right = false;
    std::uint32_t modifiers = 0;
    Key key = Key::none;
    int number = 0;                               // of a function key
    std::u16string text{};                        // committed text, or the marked composition
    std::int32_t caretInMarked = 0;
    Range clause{};                               // of the composition: what is being converted. There is no caret then
};

int& tooltipDelay();                              // milliseconds; tests set it

// What assistive technology sees (ACC-3). Rectangles are area-local.
struct Accessible {
    enum class Role { group, toolbar, button, toggle, menu, menuItem, field, choice, check, list, item, slider, label, text } role = Role::group;
    std::string name, value;
    Rect rect;
    bool enabled = true, focused = false, on = false;
    int id = 0;                                   // for press; 0: nothing to press
    std::vector<Accessible> children;
};

struct EditorImpl;
class Editor {
public:
    explicit Editor(AreaPtr);
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    void setViewport(double width, double height, double scale);
    void setTheme(bool dark, bool contrast);
    void setLanguage(const std::string&);
    bool handle(const Input&);                    // false: the host must pass the event on. Then call run
    void run(Host&);                              // does what the input asked for; no lock may be held
    bool render(void* bgra, int width, int height, std::size_t rowBytes);
    bool wantsFrame() const;

    bool takesText() const;                       // keys go through the input method
    bool inPanel() const;                         // a panel or a menu has the keyboard
    std::optional<Rect> caret() const;            // in the composition when there is one
    std::optional<Rect> composed(std::int32_t at) const;                               // a character of the composition, for the candidate window (IME-3)
    bool composing() const;
    bool vertical() const;                        // the text at the caret
    std::string cursor() const;                   // arrow, ibeam, move, resize-ew, resize-ns, hand
    std::string tooltip() const;                  // under the pointer; the editor draws it itself
    bool tooltipVisible() const;
    Rect textRect() const;                        // where the pages are, area-local
    std::optional<std::int32_t> positionAt(Point) const;
    std::optional<Rect> rectOf(std::int32_t position) const;

    Accessible accessible() const;
    void press(int id);                           // as a click on the control; then call run

    bool dragging() const;                        // text or a picture is on its way
    bool dragCopies() const;
    bool dropAt(Point);                           // shows where it would go. False: not here
    std::optional<std::int32_t> dropPosition() const;
    StoryRef dropStory() const;
    void endDrop();
private:
    std::unique_ptr<EditorImpl> impl_;
};

}  // namespace wr::ui
