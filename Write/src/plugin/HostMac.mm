// macOS: presentation, appearance, clipboard, input method and printing.
// Presentation, printing and the input view come from 4D Chart, Copyright (c) 2026 Keisuke Miyako (MIT);
// see THIRD-PARTY-NOTICES/4D-Chart.txt. The clipboard comes from 4D Draw.
#include "Adapter.h"
#include "Net.h"
#include "core/Text.h"
#include "render/Render.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#import <AppKit/AppKit.h>
#import <PDFKit/PDFKit.h>

namespace wr::plugin {

double backingScale(const DrawTarget& t) {
    if (!t.context) return 1;
    CGSize s = CGContextConvertSizeToDeviceSpace(static_cast<CGContextRef>(t.context), CGSizeMake(1, 1));
    double scale = std::fabs(s.width);
    return scale >= 1 && scale <= 4 ? scale : 1;
}

// 4D hands over a flipped context (window update) or an unflipped one (FORM SCREENSHOT, printing);
// a negative y scale means flipped. Leaves the origin at the area's bottom left, y up.
static void enter(CGContextRef c, const DrawTarget& t) {
    CGContextSaveGState(c);
    if (CGContextGetCTM(c).d < 0) {
        CGContextTranslateCTM(c, t.area.x, t.area.bottom());
        CGContextScaleCTM(c, 1, -1);
    } else {
        CGContextTranslateCTM(c, t.area.x, t.portHeight - t.area.bottom());
    }
    CGContextClipToRect(c, CGRectMake(0, 0, t.area.width, t.area.height));
}
void present(const DrawTarget& t, const void* pixels, int w, int h, std::size_t row) {
    auto c = static_cast<CGContextRef>(t.context);
    if (!c || w <= 0 || h <= 0) return;
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, pixels, row * std::size_t(h), nullptr);
    CGImageRef image = CGImageCreate(std::size_t(w), std::size_t(h), 8, 32, row, space,
                                     CGBitmapInfo(kCGBitmapByteOrder32Little) | CGBitmapInfo(kCGImageAlphaPremultipliedFirst),
                                     provider, nullptr, false, kCGRenderingIntentDefault);
    if (image) {
        enter(c, t);
        CGContextSetInterpolationQuality(c, kCGInterpolationNone);
        CGContextDrawImage(c, CGRectMake(0, 0, t.area.width, t.area.height), image);
        CGContextRestoreGState(c);
        CGImageRelease(image);
    }
    CGDataProviderRelease(provider);
    CGColorSpaceRelease(space);
}
bool presentPdf(const DrawTarget& t, const Bytes& pdf) {
    auto c = static_cast<CGContextRef>(t.context);
    if (!c) return false;
    CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, pdf.data(), pdf.size(), nullptr);
    CGPDFDocumentRef d = CGPDFDocumentCreateWithProvider(provider);
    CGPDFPageRef page = d ? CGPDFDocumentGetPage(d, 1) : nullptr;
    if (page) { enter(c, t); CGContextDrawPDFPage(c, page); CGContextRestoreGState(c); }
    if (d) CGPDFDocumentRelease(d);
    CGDataProviderRelease(provider);
    return page != nullptr;
}

bool darkMode() {
    @autoreleasepool {
        NSAppearance* a = NSApp ? NSApp.effectiveAppearance : NSAppearance.currentDrawingAppearance;
        return [[a bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]] isEqualToString:NSAppearanceNameDarkAqua];
    }
}
bool highContrast() { return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast; }
bool mouseButtonDown() { return NSEvent.pressedMouseButtons & 1; }
bool rightButtonDown() { return NSEvent.pressedMouseButtons & 2; }
void setCursor(const std::string& n) {
    @autoreleasepool {
        NSCursor* c = NSCursor.arrowCursor;
        if (n == "ibeam") c = NSCursor.IBeamCursor;
        else if (n == "move") c = NSCursor.openHandCursor;
        else if (n == "hand") c = NSCursor.pointingHandCursor;
        else if (n == "resize-ew") c = NSCursor.resizeLeftRightCursor;
        else if (n == "resize-ns") c = NSCursor.resizeUpDownCursor;
        if (NSCursor.currentCursor != c) [c set];
    }
}

// ---- clipboard ----------------------------------------------------------------------------------------------------

static Bytes bytesOf(NSData* d) { auto* p = static_cast<const std::uint8_t*>(d.bytes); return d.length ? Bytes(p, p + d.length) : Bytes{}; }
static NSData* dataOf(const Bytes& b) { return [NSData dataWithBytes:b.data() length:b.size()]; }
static NSString* const kSvg = @"public.svg-image";
static NSString* const kFragment = @"com.4d.write.fragment";
static std::string textOf(NSString* s) { const char* c = s.UTF8String; return c ? c : ""; }
static NSString* stringOf(const std::string& s) { NSString* n = [NSString stringWithUTF8String:s.c_str()]; return n ? n : @""; }

static Bytes readPicture(NSPasteboard* p) {
    for (NSString* type in @[ NSPasteboardTypePDF, kSvg, NSPasteboardTypePNG, @"public.jpeg", NSPasteboardTypeTIFF ])
        if (Bytes b = bytesOf([p dataForType:type]); !b.empty() && !pictureInfo(b).mime.empty()) return b;
    if (![NSImage canInitWithPasteboard:p]) return {};
    NSImage* image = [[[NSImage alloc] initWithPasteboard:p] autorelease];
    CGImageRef cg = [image CGImageForProposedRect:nullptr context:nil hints:nil];
    if (!cg) return {};
    NSBitmapImageRep* rep = [[[NSBitmapImageRep alloc] initWithCGImage:cg] autorelease];
    rep.size = image.size;
    return bytesOf([rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]);
}
Host::Clipboard readClipboard() {
    @autoreleasepool {
        NSPasteboard* p = NSPasteboard.generalPasteboard;
        Host::Clipboard c;
        c.fragment = bytesOf([p dataForType:kFragment]);
        c.text = textOf([p stringForType:NSPasteboardTypeString]);
        c.html = textOf([p stringForType:NSPasteboardTypeHTML]);
        if (Bytes b = bytesOf([p dataForType:NSPasteboardTypeRTF]); !b.empty()) c.rtf.assign(b.begin(), b.end());
        c.picture = readPicture(p);
        return c;
    }
}
void writeClipboard(const Host::Clipboard& c) {
    @autoreleasepool {
        NSPasteboard* p = NSPasteboard.generalPasteboard;
        [p clearContents];
        if (!c.fragment.empty()) [p setData:dataOf(c.fragment) forType:kFragment];
        if (!c.rtf.empty()) [p setData:[NSData dataWithBytes:c.rtf.data() length:c.rtf.size()] forType:NSPasteboardTypeRTF];
        if (!c.html.empty()) [p setString:stringOf(c.html) forType:NSPasteboardTypeHTML];
        if (!c.text.empty()) [p setString:stringOf(c.text) forType:NSPasteboardTypeString];
        if (c.picture.empty()) return;
        std::string mime = pictureInfo(c.picture).mime;
        if (mime == "image/svg+xml") [p setData:dataOf(c.picture) forType:kSvg];
        if (mime == "application/pdf") [p setData:dataOf(c.picture) forType:NSPasteboardTypePDF];
        Bytes png;
        if (mime == "image/png") png = c.picture;
        else if (AssetPtr a = makeAsset(c.picture)) png = rasterize(*a, 2);
        if (!png.empty()) [p setData:dataOf(png) forType:NSPasteboardTypePNG];
    }
}

std::string nativePath(const std::string& path) {
    if (path.empty() || path[0] == '/' || path.find(':') == std::string::npos) return path;
    @autoreleasepool {
        CFStringRef s = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(path.data()), CFIndex(path.size()), kCFStringEncodingUTF8, false);
        if (!s) return path;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        CFURLRef url = CFURLCreateWithFileSystemPath(nullptr, s, kCFURLHFSPathStyle, path.back() == ':');
#pragma clang diagnostic pop
        CFRelease(s);
        if (!url) return path;
        char b[4096];
        std::string out = path;
        if (CFURLGetFileSystemRepresentation(url, true, reinterpret_cast<UInt8*>(b), sizeof b)) out = b;
        if (path.back() == ':' && out.back() != '/') out += '/';
        CFRelease(url);
        return out;
    }
}

std::string systemPathOf(const std::string& path) {
    if (path.empty() || path[0] != '/') return path;
    @autoreleasepool {
        CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(path.data()), CFIndex(path.size()), path.back() == '/');
        if (!url) return path;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        CFStringRef s = CFURLCopyFileSystemPath(url, kCFURLHFSPathStyle);
#pragma clang diagnostic pop
        CFRelease(url);
        if (!s) return path;
        std::string out = [(__bridge NSString*)s UTF8String];
        CFRelease(s);
        return out;
    }
}

// ---- printing --------------------------------------------------------------------------------------------------------

// 4D reports the print queue's name (HP_OfficeJet_9010), AppKit wants the display name.
static NSPrinter* printerNamed(const std::string& name) {
    NSString* n = name.empty() ? nil : [NSString stringWithUTF8String:name.c_str()];
    if (!n) return nil;
    if (NSPrinter* p = [NSPrinter printerWithName:n]) return p;
    PMPrinter queue = PMPrinterCreateFromPrinterID((__bridge CFStringRef)n);
    if (!queue) return nil;
    NSString* display = (__bridge NSString*)PMPrinterGetName(queue);
    NSPrinter* p = display ? [NSPrinter printerWithName:display] : nil;
    PMRelease(queue);
    return p;
}
static Err printFile(const PrintJob& job, NSString* spool) {
    @autoreleasepool {
        if (!NSApp) return Err::unavailable;
        PDFDocument* d = [[[PDFDocument alloc] initWithURL:[NSURL fileURLWithPath:spool]] autorelease];
        if (!d || !d.pageCount) return Err::print;
        const PrintSettings& s = job.settings;
        NSPrintInfo* info = [[[NSPrintInfo sharedPrintInfo] copy] autorelease];
        info.horizontallyCentered = info.verticallyCentered = YES;
        info.orientation = job.paperWidth > job.paperHeight ? NSPaperOrientationLandscape : NSPaperOrientationPortrait;
        info.paperSize = NSMakeSize(job.paperWidth, job.paperHeight);
        info.leftMargin = info.rightMargin = info.topMargin = info.bottomMargin = 0;
        if (NSPrinter* p = printerNamed(job.printer)) info.printer = p;
        else if (!s.printer.empty() && tracing()) std::fprintf(stderr, "WR printer %s is not here: the default one is used\n", s.printer.c_str());
        info.dictionary[NSPrintCopies] = @(std::max(1, s.copies));
        info.dictionary[NSPrintMustCollate] = @(s.collate);
        if (s.duplex) {
            PMSetDuplex(static_cast<PMPrintSettings>(info.PMPrintSettings), s.binding ? kPMDuplexTumble : kPMDuplexNoTumble);
            [info updateFromPMPrintSettings];
        }
        bool toFile = s.destination != 1 && !s.path.empty();
        if (toFile) {
            info.jobDisposition = NSPrintSaveJob;
            info.dictionary[NSPrintJobSavingURL] = [NSURL fileURLWithPath:stringOf(s.path)];
        }
        NSPrintOperation* o = [d printOperationForPrintInfo:info scalingMode:kPDFPrintPageScaleDownToFit autoRotate:YES];
        if (!o) return Err::print;
        o.jobTitle = stringOf(job.title);
        o.showsPrintPanel = job.dialog && !toFile;
        o.showsProgressPanel = job.dialog && !toFile;
        return [o runOperation] ? Err::ok : job.dialog ? Err::cancelled : Err::print;
    }
}
// Pages go to a PDF in the temporary folder as they are laid out; the system prints that file.
class MacPrinter final : public Printer {
public:
    explicit MacPrinter(const PrintJob& job) : job_(job) {
        @autoreleasepool { spool_ = [[NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"4D Write %@.pdf", NSUUID.UUID.UUIDString]] retain]; }
        PrintSettings s = job.settings;
        FILE* f = std::fopen(spool_.fileSystemRepresentation, "wb");
        file_.reset(f, [](FILE* x) { if (x) std::fclose(x); });
        if (f) pdf_ = filePrinter([file = file_](const std::uint8_t* d, std::size_t n) { return std::fwrite(d, 1, n, file.get()) == n; }, s);
    }
    ~MacPrinter() override { pdf_.reset(); file_.reset(); std::remove(spool_.fileSystemRepresentation); [spool_ release]; }
    Err add(const LayoutPtr& l) override { return pdf_ ? pdf_->add(l) : Err::print; }
    Err finish() override {
        if (!pdf_) return Err::print;
        if (Err e = pdf_->finish(); e != Err::ok) return e;
        pdf_.reset();
        file_.reset();                            // closed, so that all of it is there
        Err e = Err::cooperative;
        runOnMainThread([&] { e = printFile(job_, spool_); });
        return e;
    }
private:
    PrintJob job_;
    NSString* spool_ = nil;
    std::shared_ptr<FILE> file_;
    std::unique_ptr<Printer> pdf_;
};
Result<std::unique_ptr<Printer>> startPrinting(const PrintJob& job) { return {std::make_unique<MacPrinter>(job), Err::ok}; }

// ---- spelling ----------------------------------------------------------------------------------------------------------

static NSString* dictionaryFor(NSSpellChecker* c, const std::string& language) {
    if (language.empty()) return c.language;
    NSString* want = [stringOf(language) stringByReplacingOccurrencesOfString:@"-" withString:@"_"];
    NSArray<NSString*>* all = c.availableLanguages;
    if ([all containsObject:want]) return want;
    NSString* two = [want componentsSeparatedByString:@"_"].firstObject;
    if ([all containsObject:two]) return two;
    for (NSString* l in all) if ([l hasPrefix:two]) return l;
    return nil;
}
std::vector<Range> misspelled(const std::u16string& text, const std::string& language) {
    std::vector<Range> out;
    if (language.rfind("ja", 0) == 0 || text.empty()) return out;                // SPL-3
    runOnMainThread([&] {
        @autoreleasepool {
            NSSpellChecker* c = NSSpellChecker.sharedSpellChecker;
            NSString* l = dictionaryFor(c, language);
            if (!l) return;
            NSString* s = [NSString stringWithCharacters:reinterpret_cast<const unichar*>(text.data()) length:text.size()];
            for (NSUInteger at = 0; at < s.length;) {
                NSRange r = [c checkSpellingOfString:s startingAt:NSInteger(at) language:l wrap:NO inSpellDocumentWithTag:0 wordCount:nullptr];
                if (r.location == NSNotFound || !r.length || r.location < at) break;
                out.push_back({std::int32_t(r.location), std::int32_t(NSMaxRange(r))});
                at = NSMaxRange(r);
            }
        }
    });
    return out;
}
std::vector<std::string> suggestions(const std::string& word, const std::string& language) {
    std::vector<std::string> out;
    runOnMainThread([&] {
        @autoreleasepool {
            NSSpellChecker* c = NSSpellChecker.sharedSpellChecker;
            NSString* w = stringOf(word), *l = dictionaryFor(c, language);
            if (l) for (NSString* g in [c guessesForWordRange:NSMakeRange(0, w.length) inString:w language:l inSpellDocumentWithTag:0]) out.push_back(textOf(g));
        }
    });
    return out;
}
void learn(const std::string& word) { runOnMainThread([&] { @autoreleasepool { [NSSpellChecker.sharedSpellChecker learnWord:stringOf(word)]; } }); }

}  // namespace wr::plugin

// ---- text input -------------------------------------------------------------------------------------------------------
// While text is typed, a 1 x 1 view in the area's window is first responder and routes keys through
// interpretKeyEvents:, so the input method sees them. It never takes the mouse. Ending may run in 4D's own
// process context, where HIToolbox must not be called: the view only gives up first responder.

@interface WRTextInputView : NSView <NSTextInputClient> {
@public
    wr::plugin::TextInputClient* client;          // null: detached
    wr::Rect area;
    NSResponder* previous;                        // not retained: 4D's own responder
    NSView* target;                               // not retained: the view under the area, redisplayed after input
    NSString* marked;
}
@end

static std::u16string toUtf16(id string) {
    NSString* s = [string isKindOfClass:NSAttributedString.class] ? [(NSAttributedString*)string string] : (NSString*)string;
    std::u16string w(s.length, u'\0');
    if (s.length) [s getCharacters:reinterpret_cast<unichar*>(w.data()) range:NSMakeRange(0, s.length)];
    return w;
}

// What a screen reader sees: the editor's controls, and its document as a text area. The elements are made
// again each time they are asked for, and hold no reference to the editor.
static NSRect screenRect(WRTextInputView* v, wr::Rect r) {
    NSView* host = v.superview;
    if (!host || !v.window) return NSZeroRect;
    NSRect n = NSMakeRect(v->area.x + r.x, v->area.y + r.y, std::max(1.0, r.width), std::max(1.0, r.height));
    if (!host.isFlipped) n.origin.y = host.bounds.size.height - NSMaxY(n);
    return [v.window convertRectToScreen:[host convertRect:n toView:nil]];
}
@interface WRElement : NSAccessibilityElement {
@public
    WRTextInputView* view;
    int press;
}
@end
@implementation WRElement
- (void)dealloc { [view release]; [super dealloc]; }
- (BOOL)accessibilityPerformPress {
    if (!press || !view->client) return NO;
    view->client->press(press);
    [view->target setNeedsDisplay:YES];
    return YES;
}
@end
@interface WRTextElement : WRElement
@end
@implementation WRTextElement
- (NSString*)all { auto d = view->client ? view->client->document() : std::pair<std::u16string, wr::Range>(); return [NSString stringWithCharacters:reinterpret_cast<const unichar*>(d.first.data()) length:d.first.size()]; }
- (NSRange)inside:(NSRange)r { NSUInteger n = [self all].length; r.location = std::min(r.location, n); r.length = std::min(r.length, n - r.location); return r; }
- (id)accessibilityValue { return [self all]; }
- (NSInteger)accessibilityNumberOfCharacters { return NSInteger([self all].length); }
- (NSRange)accessibilitySelectedTextRange { if (!view->client) return NSMakeRange(0, 0); wr::Range r = view->client->document().second; return NSMakeRange(NSUInteger(r.first), NSUInteger(r.last - r.first)); }
- (void)setAccessibilitySelectedTextRange:(NSRange)r { if (view->client) { r = [self inside:r]; view->client->select({std::int32_t(r.location), std::int32_t(NSMaxRange(r))}); [view->target setNeedsDisplay:YES]; } }
- (NSString*)accessibilitySelectedText { return [[self all] substringWithRange:[self inside:[self accessibilitySelectedTextRange]]]; }
- (NSString*)accessibilityStringForRange:(NSRange)r { return [[self all] substringWithRange:[self inside:r]]; }
- (NSAttributedString*)accessibilityAttributedStringForRange:(NSRange)r { return [[[NSAttributedString alloc] initWithString:[self accessibilityStringForRange:r]] autorelease]; }
- (NSRange)accessibilityRangeForIndex:(NSInteger)i { return [[self all] rangeOfComposedCharacterSequenceAtIndex:NSUInteger(std::max<NSInteger>(0, std::min<NSInteger>(i, [self accessibilityNumberOfCharacters] - 1)))]; }
- (NSRect)accessibilityFrameForRange:(NSRange)r { auto a = view->client ? view->client->rectOf(std::int32_t(r.location)) : std::nullopt; return a ? screenRect(view, *a) : NSZeroRect; }
// Lines are paragraphs here.
- (NSInteger)accessibilityLineForIndex:(NSInteger)i { NSString* s = [self all]; NSInteger n = 0; for (NSUInteger k = 0; k < std::min(NSUInteger(std::max<NSInteger>(0, i)), s.length); ++k) n += [s characterAtIndex:k] == '\r'; return n; }
- (NSRange)accessibilityRangeForLine:(NSInteger)line {
    NSString* s = [self all];
    NSUInteger from = 0;
    for (; line > 0; --line) { NSRange r = [s rangeOfString:@"\r" options:0 range:NSMakeRange(from, s.length - from)]; if (r.location == NSNotFound) return NSMakeRange(s.length, 0); from = r.location + 1; }
    NSRange r = [s rangeOfString:@"\r" options:0 range:NSMakeRange(from, s.length - from)];
    return NSMakeRange(from, (r.location == NSNotFound ? s.length : r.location + 1) - from);
}
@end
static WRElement* elementOf(WRTextInputView* v, const wr::ui::Accessible& a, id parent, WRElement** focused) {
    using R = wr::ui::Accessible::Role;
    bool text = a.role == R::text;
    WRElement* e = [[[(text ? WRTextElement.class : WRElement.class) alloc] init] autorelease];
    e->view = [v retain];
    e->press = a.id;
    NSAccessibilityRole role = NSAccessibilityGroupRole;
    switch (a.role) {
        case R::toolbar: role = NSAccessibilityToolbarRole; break;
        case R::button: role = NSAccessibilityButtonRole; break;
        case R::toggle: case R::check: role = NSAccessibilityCheckBoxRole; break;
        case R::menu: role = a.id ? NSAccessibilityMenuButtonRole : NSAccessibilityMenuRole; break;
        case R::menuItem: role = NSAccessibilityMenuItemRole; break;
        case R::field: role = NSAccessibilityTextFieldRole; break;
        case R::choice: role = NSAccessibilityPopUpButtonRole; break;
        case R::list: role = NSAccessibilityListRole; break;
        case R::slider: role = NSAccessibilitySliderRole; break;
        case R::label: case R::item: role = NSAccessibilityStaticTextRole; break;
        case R::text: role = NSAccessibilityTextAreaRole; break;
        default: break;
    }
    e.accessibilityRole = role;
    e.accessibilityLabel = wr::plugin::stringOf(a.name);
    if (a.role == R::toggle) e.accessibilityValue = @(a.on);
    else if (a.role == R::check) e.accessibilityValue = @(std::atoi(a.value.c_str()));
    else if (!text) e.accessibilityValue = wr::plugin::stringOf(a.role == R::label ? a.name : a.value);
    e.accessibilityEnabled = a.enabled;
    e.accessibilityFrame = screenRect(v, a.rect);
    e.accessibilityParent = parent;
    if (a.focused) { e.accessibilityFocused = YES; *focused = e; }
    NSMutableArray* children = [NSMutableArray array];
    for (const auto& c : a.children) [children addObject:elementOf(v, c, e, focused)];
    e.accessibilityChildren = children;
    return e;
}

@implementation WRTextInputView
- (BOOL)isAccessibilityElement { return client != nullptr; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityGroupRole; }
- (NSString*)accessibilityLabel { return @"4D Write"; }
- (NSRect)accessibilityFrame { return screenRect(self, {0, 0, area.width, area.height}); }
- (NSArray*)accessibilityChildren {
    if (!client) return @[];
    WRElement* focused = nil;
    NSMutableArray* out = [NSMutableArray array];
    for (const auto& c : client->accessible().children) [out addObject:elementOf(self, c, self, &focused)];
    return out;
}
- (id)accessibilityFocusedUIElement {
    if (!client) return nil;
    WRElement* focused = nil;
    for (const auto& c : client->accessible().children) elementOf(self, c, self, &focused);
    return focused ? (id)focused : self;
}
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)isFlipped { return YES; }
- (NSView*)hitTest:(NSPoint)point { return nil; }
- (BOOL)resignFirstResponder {
    // The focus moved (a click in another field). The responder chain is changing: detach without touching it.
    if (client) {
        auto* c = client;
        client = nullptr;
        c->focusLost();
        [target setNeedsDisplay:YES];
        [self retain];
        dispatch_async(dispatch_get_main_queue(), ^{ [self removeFromSuperview]; [self release]; });
    }
    return YES;
}
- (void)dealloc { [marked release]; [super dealloc]; }
- (void)changed {
    [target setNeedsDisplay:YES];
    if (NSWorkspace.sharedWorkspace.voiceOverEnabled) { NSAccessibilityPostNotification(self, NSAccessibilitySelectedTextChangedNotification); NSAccessibilityPostNotification(self, NSAccessibilityFocusedUIElementChangedNotification); }
}
- (void)keyDown:(NSEvent*)event {
    if (!client) return;
    std::uint32_t with = (event.modifierFlags & NSEventModifierFlagShift ? wr::ui::shift : 0u) | (event.modifierFlags & NSEventModifierFlagOption ? wr::ui::option : 0u) | (event.modifierFlags & NSEventModifierFlagCommand ? wr::ui::command : 0u);
    if (!marked.length) {                                                         // the original's keys: Home and End for lines, Command for words and paragraphs
        using wr::ui::Key;
        Key direct = event.keyCode == 115 ? Key::home : event.keyCode == 119 ? Key::end : Key::none;
        if (with & wr::ui::command) switch (event.keyCode) {
            case 123: direct = Key::left; break;
            case 124: direct = Key::right; break;
            case 125: direct = Key::down; break;
            case 126: direct = Key::up; break;
            case 51: direct = Key::backspace; break;
            case 117: direct = Key::del; break;
            default: break;
        }
        if (direct != Key::none) { client->key(direct, with); [self changed]; return; }
    }
    if (event.modifierFlags & NSEventModifierFlagCommand) { [previous keyDown:event]; return; }
    if (event.keyCode == 76 && !marked.length) { client->key(wr::ui::Key::keypadEnter, 0); [self changed]; return; }     // Enter is not Return
    if (event.keyCode == 36 && !marked.length) {                                 // with its modifiers: a line break, or the cell above
        std::uint32_t m = (event.modifierFlags & NSEventModifierFlagShift ? wr::ui::shift : 0u) | (event.modifierFlags & NSEventModifierFlagOption ? wr::ui::option : 0u) | (event.modifierFlags & NSEventModifierFlagControl ? wr::ui::control : 0u);
        client->key(wr::ui::Key::enter, m);
        [self changed];
        return;
    }
    [self interpretKeyEvents:@[ event ]];
    [self changed];
}
- (void)insertText:(id)string replacementRange:(NSRange)range {
    if (!client) return;
    [marked release];
    marked = nil;
    client->insertText(toUtf16(string));
    [self changed];
}
- (void)setMarkedText:(id)string selectedRange:(NSRange)selected replacementRange:(NSRange)range {
    if (!client) return;
    std::u16string w = toUtf16(string);
    [marked release];
    marked = w.empty() ? nil : [[NSString alloc] initWithCharacters:reinterpret_cast<const unichar*>(w.data()) length:w.size()];
    client->setMarkedText(w, std::int32_t(std::min<NSUInteger>(selected.location, w.size())));
    [self changed];
}
- (void)unmarkText {
    if (!client || !marked) return;
    std::u16string w = toUtf16(marked);
    [marked release];
    marked = nil;
    client->insertText(w);
    [self changed];
}
- (BOOL)hasMarkedText { return marked.length > 0; }
- (NSRange)markedRange { return marked.length ? NSMakeRange(0, marked.length) : NSMakeRange(NSNotFound, 0); }
- (NSRange)selectedRange { return NSMakeRange(marked.length, 0); }
- (NSArray<NSAttributedStringKey>*)validAttributesForMarkedText { return @[]; }
- (NSAttributedString*)attributedSubstringForProposedRange:(NSRange)range actualRange:(NSRangePointer)actual { return nil; }
- (NSUInteger)characterIndexForPoint:(NSPoint)point { return NSNotFound; }
- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actual {
    auto r = client ? client->caret() : std::nullopt;
    NSView* host = self.superview;
    if (!r || !host || !self.window) return NSZeroRect;
    NSRect n = NSMakeRect(area.x + r->x, area.y + r->y, std::max(1.0, r->width), std::max(1.0, r->height));
    if (!host.isFlipped) n.origin.y = host.bounds.size.height - NSMaxY(n);
    return [self.window convertRectToScreen:[host convertRect:n toView:nil]];
}
- (void)doCommandBySelector:(SEL)selector {
    if (!client) return;
    using wr::ui::Key;
    struct Map { const char* name; Key key; std::uint32_t modifiers; };
    constexpr auto kShift = wr::ui::shift, kWord = wr::ui::option, kAll = wr::ui::command;
    static const Map map[] = {
        {"deleteBackward:", Key::backspace, 0}, {"deleteForward:", Key::del, 0}, {"deleteWordBackward:", Key::backspace, kWord}, {"deleteWordForward:", Key::del, kWord},
        {"deleteToBeginningOfLine:", Key::backspace, kAll}, {"deleteToEndOfLine:", Key::del, kAll}, {"deleteToEndOfParagraph:", Key::del, kAll},
        {"moveLeft:", Key::left, 0}, {"moveRight:", Key::right, 0}, {"moveUp:", Key::up, 0}, {"moveDown:", Key::down, 0},
        {"moveBackward:", Key::left, 0}, {"moveForward:", Key::right, 0},
        {"moveLeftAndModifySelection:", Key::left, kShift}, {"moveRightAndModifySelection:", Key::right, kShift},
        {"moveUpAndModifySelection:", Key::up, kShift}, {"moveDownAndModifySelection:", Key::down, kShift},
        {"moveWordLeft:", Key::left, kWord}, {"moveWordRight:", Key::right, kWord},
        {"moveWordLeftAndModifySelection:", Key::left, kWord | kShift}, {"moveWordRightAndModifySelection:", Key::right, kWord | kShift},
        {"moveToBeginningOfParagraph:", Key::up, kWord}, {"moveToEndOfParagraph:", Key::down, kWord},
        {"moveParagraphBackwardAndModifySelection:", Key::up, kWord | kShift}, {"moveParagraphForwardAndModifySelection:", Key::down, kWord | kShift},
        {"moveToBeginningOfLine:", Key::home, 0}, {"moveToLeftEndOfLine:", Key::home, 0}, {"moveToEndOfLine:", Key::end, 0}, {"moveToRightEndOfLine:", Key::end, 0},
        {"moveToBeginningOfLineAndModifySelection:", Key::home, kShift}, {"moveToLeftEndOfLineAndModifySelection:", Key::home, kShift},
        {"moveToEndOfLineAndModifySelection:", Key::end, kShift}, {"moveToRightEndOfLineAndModifySelection:", Key::end, kShift},
        {"scrollToBeginningOfDocument:", Key::home, kAll}, {"scrollToEndOfDocument:", Key::end, kAll},
        {"moveToBeginningOfDocument:", Key::home, kAll}, {"moveToEndOfDocument:", Key::end, kAll},
        {"moveToBeginningOfDocumentAndModifySelection:", Key::home, kAll | kShift}, {"moveToEndOfDocumentAndModifySelection:", Key::end, kAll | kShift},
        {"scrollPageUp:", Key::pageUp, 0}, {"scrollPageDown:", Key::pageDown, 0}, {"pageUp:", Key::pageUp, 0}, {"pageDown:", Key::pageDown, 0},
        {"pageUpAndModifySelection:", Key::pageUp, kShift}, {"pageDownAndModifySelection:", Key::pageDown, kShift},
        {"insertNewline:", Key::enter, 0}, {"insertLineBreak:", Key::enter, kShift}, {"insertNewlineIgnoringFieldEditor:", Key::enter, 0},
        {"insertTab:", Key::tab, 0}, {"insertBacktab:", Key::tab, kShift}, {"cancelOperation:", Key::escape, 0},
    };
    for (const Map& m : map) if (!std::strcmp(sel_getName(selector), m.name)) { client->key(m.key, m.modifiers); return; }
}
@end

namespace wr::plugin {
namespace {

// WR_IME_TEST: keys through NSApp, then the calls an input method makes for a composition and its commit.
void selfTest(WRTextInputView* view) {
    auto after = [](double seconds, void (^block)(void)) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(seconds * NSEC_PER_SEC)), dispatch_get_main_queue(), block);
    };
    static bool done = false;
    if (std::exchange(done, true)) return;
    [view retain];
    after(0.2, ^{
        for (NSString* c in @[ @"a", @"b" ]) for (NSEventType type : {NSEventTypeKeyDown, NSEventTypeKeyUp})
            [NSApp postEvent:[NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:view.window.windowNumber context:nil
                characters:c charactersIgnoringModifiers:c isARepeat:NO keyCode:[c isEqualToString:@"a"] ? 0 : 11] atStart:NO];
    });
    after(0.6, ^{ if (view->client) [view setMarkedText:@"にほん" selectedRange:NSMakeRange(3, 0) replacementRange:NSMakeRange(NSNotFound, 0)]; });
    after(1.2, ^{
        NSRect r = [view firstRectForCharacterRange:NSMakeRange(0, 0) actualRange:nullptr];
        if (tracing()) std::fprintf(stderr, "WR ime caret %.0f,%.0f %.0fx%.0f\n", r.origin.x, r.origin.y, r.size.width, r.size.height);
        if (view->client) [view insertText:@"日本" replacementRange:NSMakeRange(NSNotFound, 0)];
        [view release];
    });
}

class MacTextInput final : public TextInput {
public:
    ~MacTextInput() override { end(); [view_ release]; }
    bool begin(TextInputClient& client, const Rect& area) override {
        @autoreleasepool {
            if (active()) { view_->area = area; return true; }
            [view_ release];
            view_ = nil;
            NSWindow* window = NSApp.keyWindow;
            NSView* content = window.contentView;
            if (!content) return false;
            NSPoint inside = NSMakePoint(area.x + 1, area.y + 1);
            if (!content.isFlipped) inside.y = content.bounds.size.height - inside.y;
            view_ = [[WRTextInputView alloc] initWithFrame:NSMakeRect(0, 0, 1, 1)];
            view_->client = &client;              // set first: becoming first responder may already send area events
            view_->area = area;
            view_->previous = window.firstResponder;
            view_->target = [content hitTest:[content convertPoint:inside toView:content.superview]];
            if (!view_->target) view_->target = content;
            [content addSubview:view_];
            if (![window makeFirstResponder:view_]) { view_->client = nullptr; [view_ removeFromSuperview]; return false; }
            if (tracing()) std::fprintf(stderr, "WR text input begins\n");
            if (std::getenv("WR_IME_TEST")) selfTest(view_);
            return true;
        }
    }
    void end() override {
        @autoreleasepool {
            if (!active()) return;
            view_->client = nullptr;
            NSWindow* window = view_.window;
            if (window && window.firstResponder == view_) {
                NSResponder* p = view_->previous;
                BOOL restored = [p isKindOfClass:NSView.class] && [(NSView*)p window] == window && [window makeFirstResponder:p];
                if (!restored) [window makeFirstResponder:nil];
            }
            [view_->target setNeedsDisplay:YES];
            [view_ removeFromSuperview];
            if (tracing()) std::fprintf(stderr, "WR text input ends\n");
        }
    }
    bool active() const override { return view_ && view_->client; }
    bool ownsFocus() const override { return active(); }
private:
    WRTextInputView* view_ = nil;
};
}  // namespace

std::unique_ptr<TextInput> TextInput::create() { return std::make_unique<MacTextInput>(); }

}  // namespace wr::plugin

// ---- pictures from the web -------------------------------------------------------------------------------------------------

@interface WRDownload : NSObject <NSURLSessionDataDelegate> {
@public
    NSMutableData* data;
    dispatch_semaphore_t done;
    BOOL failed;
}
@end
@implementation WRDownload
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task willPerformHTTPRedirection:(NSHTTPURLResponse*)response newRequest:(NSURLRequest*)request completionHandler:(void (^)(NSURLRequest*))next {
    next(wr::plugin::publicUrl(request.URL.absoluteString.UTF8String) ? request : nil);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)more {
    if (data.length + more.length > 20u << 20) { failed = YES; [task cancel]; return; }
    [data appendData:more];
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
    NSInteger status = [task.response isKindOfClass:NSHTTPURLResponse.class] ? ((NSHTTPURLResponse*)task.response).statusCode : 0;
    if (error || status != 200) failed = YES;
    dispatch_semaphore_signal(done);
}
- (void)dealloc { [data release]; dispatch_release(done); [super dealloc]; }
@end

namespace wr::plugin {
Bytes download(const std::string& url) {
    if (!publicUrl(url)) return {};
    @autoreleasepool {
        NSURL* u = [NSURL URLWithString:stringOf(url)];
        if (!u) return {};
        WRDownload* d = [[[WRDownload alloc] init] autorelease];
        d->data = [[NSMutableData alloc] init];
        d->done = dispatch_semaphore_create(0);
        NSURLSessionConfiguration* c = NSURLSessionConfiguration.ephemeralSessionConfiguration;       // no cookies, nothing kept
        c.timeoutIntervalForResource = 10;
        NSURLSession* s = [NSURLSession sessionWithConfiguration:c delegate:d delegateQueue:nil];
        [[s dataTaskWithURL:u] resume];
        dispatch_semaphore_wait(d->done, DISPATCH_TIME_FOREVER);                 // the session itself ends after 10 seconds
        [s finishTasksAndInvalidate];
        return d->failed ? Bytes{} : bytesOf(d->data);
    }
}
}  // namespace wr::plugin
