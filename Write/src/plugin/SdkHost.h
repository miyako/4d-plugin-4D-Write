// The core's Host on the 4D SDK, and the conversions both sides of it need.
#pragma once
#include "Adapter.h"
#include "4DPluginAPI.h"
#include <utility>

namespace wr::plugin {

std::string utf8(const PA_Unichar*, PA_long32 length);
std::string utf8(PA_Unistring&);
inline PA_Unichar* unichars(std::u16string& s) { return reinterpret_cast<PA_Unichar*>(s.data()); }

// A 4D variable that is cleared when it goes out of scope.
class Var {
public:
    Var() = default;
    explicit Var(PA_Variable v) : v_(v), used_(true) {}
    static Var number(std::int32_t);
    static Var real(double);
    static Var text(const std::string&);
    static Var of(PA_VariableKind k) { return Var(PA_CreateVariable(k)); }
    static Var table(std::int32_t table);
    Var(Var&& o) noexcept : v_(o.v_), used_(std::exchange(o.used_, false)) {}
    Var& operator=(Var&& o) noexcept { std::swap(v_, o.v_); std::swap(used_, o.used_); return *this; }
    ~Var() { if (used_) PA_ClearVariable(&v_); }
    PA_VariableKind kind() const { return v_.fType == eVK_Undefined ? eVK_Undefined : PA_GetVariableKind(v_); }
    double toNumber() const;
    std::string toText() const;
    PA_Variable& raw() { return v_; }
    PA_Variable release() { used_ = false; return v_; }
private:
    PA_Variable v_{};
    bool used_ = false;
};
Var run4D(PA_long32 command, std::vector<Var>& args);
Var run4D(PA_long32 command);
Var parseJson(const std::string&);
Var pointerTo(const std::string& variable);
std::string pointedName(const PointerBlock&);     // "" for a field
Bytes pictureBytes(PA_Picture);                   // SVG, PDF, PNG or JPEG; others are converted. Empty: none
PA_Picture makePicture4D(const Bytes&);

bool cooperative();                               // the current process may use the interface

class SdkHost final : public Host {
public:
    std::int32_t process() override { return PA_GetCurrentProcessNumber(); }
    bool cooperative() override { return plugin::cooperative(); }
    bool interactive() override;
    std::string language() override;

    bool callMethod(const std::string&, const std::vector<Arg>&, std::int32_t* result = nullptr) override;
    Result<Shown> compute(const Object&) override;
    bool validExpression(const std::string&) override;
    Result<FieldInfo> fieldInfo(std::int32_t table, std::int32_t field) override;
    std::pair<std::int32_t, std::int32_t> findField(const std::string& table, const std::string& field) override;
    std::int32_t tableCount() override { return PA_CountTables(); }
    Err eachRecord(std::int32_t table, const std::function<bool(std::int32_t, std::int32_t)>&) override;
    Bytes readField(std::int32_t table, std::int32_t field) override;

    Result<Bytes> readFile(const std::string&) override;
    Err writeFile(const std::string&, const Bytes&) override;
    bool fileExists(const std::string&) override;
    std::string systemPath(const std::string&) override;
    Result<Bytes> readTemplate(const std::string&, bool onServer) override;
    Err writeTemplate(const std::string&, const Bytes&, bool onServer) override;
    std::string fullPath(const std::string&) override;
    std::function<bool(const std::uint8_t*, std::size_t)> openFile(const std::string&) override;
    Result<std::string> chooseFile(bool save, const std::string& suggestion, Format&) override;
    void setOk(bool) override;
    Bytes fetch(const std::string& url) override { return download(url); }
    void openUrl(const std::string&) override;

    void alert(const std::string&) override;
    bool confirm(const std::string& message, const std::string& ok, const std::string& cancel) override;
    void beep() override;
    Clipboard readClipboard() override { return plugin::readClipboard(); }
    void writeClipboard(const Clipboard& c) override { plugin::writeClipboard(c); }

    Result<std::unique_ptr<Printer>> openPrinter(PrintSettings&, double, double, const std::string& title, bool dialog) override;
    Err pageSetup(PrintSettings&, double& width, double& height) override;
    std::vector<Paper> papers() override;
    std::string printer() override;

    void redraw(const Area&) override;            // these three in PluginArea.cpp
    Err fullWindow(const AreaPtr&) override;
    void saveInField(const AreaPtr&) override;
    std::vector<Range> misspelled(const std::u16string& s, const std::string& l) override { return plugin::misspelled(s, l); }
    std::vector<std::string> suggestions(const std::string& s, const std::string& l) override { return plugin::suggestions(s, l); }
    void learn(const std::string& s) override { plugin::learn(s); }
};
SdkHost& host();

}  // namespace wr::plugin
