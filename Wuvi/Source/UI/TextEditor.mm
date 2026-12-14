#include "TextEditor.h"
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>   // (the input sources: TIS)
#include <algorithm>
#include <cmath>

// The editor itself: the Mac's text view, answering the editing keys itself (Wuvi has no Edit menu, which is where
// macOS would send Cmd-A / C / V / X / Z)
@interface WuviTextView : NSTextView
@end

@implementation WuviTextView
- (BOOL) performKeyEquivalent: (NSEvent*) e
{
    if (self.window.firstResponder != self) return [super performKeyEquivalent: e];
    const NSEventModifierFlags mods = e.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask;
    if ((mods & NSEventModifierFlagCommand) == 0) return [super performKeyEquivalent: e];
    const bool shift = (mods & NSEventModifierFlagShift) != 0;
    NSString* k = e.charactersIgnoringModifiers.lowercaseString;
    if ([k isEqualToString: @"a"]) { [self selectAll: nil]; return YES; }
    if ([k isEqualToString: @"c"]) { [self copy: nil]; return YES; }
    if ([k isEqualToString: @"x"]) { [self cut: nil]; return YES; }
    if ([k isEqualToString: @"v"]) { [self paste: nil]; return YES; }
    if ([k isEqualToString: @"z"])
    {
        if (shift) [self.undoManager redo]; else [self.undoManager undo];
        return YES;
    }
    return [super performKeyEquivalent: e];
}
@end

// A pop-up menu's chosen item
@interface WuviMenuTarget : NSObject
@property (nonatomic) NSInteger chosen;
- (void) pick: (NSMenuItem*) item;
@end
@implementation WuviMenuTarget
- (void) pick: (NSMenuItem*) item { self.chosen = item.tag; }
@end

// Is Hebrew one of the Mac's input languages (an enabled keyboard input source that types it)? Asked once.
static bool hebrewInput()
{
    static const bool yes = []
    {
        bool found = false;
        NSDictionary* only = @{ (__bridge NSString*) kTISPropertyInputSourceCategory: (__bridge NSString*) kTISCategoryKeyboardInputSource };
        CFArrayRef list = TISCreateInputSourceList ((__bridge CFDictionaryRef) only, false);   // (enabled ones)
        if (list != nullptr)
        {
            for (CFIndex i = 0; i < CFArrayGetCount (list) && ! found; ++i)
            {
                auto src = (TISInputSourceRef) CFArrayGetValueAtIndex (list, i);
                auto langs = (__bridge NSArray*) TISGetInputSourceProperty (src, kTISPropertyInputSourceLanguages);
                for (NSString* l in langs) if ([l hasPrefix: @"he"] || [l hasPrefix: @"iw"]) { found = true; break; }
            }
            CFRelease (list);
        }
        return found;
    }();
    return yes;
}

// The font list (a popover): a search field, then each family's name and a sample in its own font
@interface WuviFontList : NSViewController <NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate>
@property (nonatomic, copy) NSArray<NSString*>* all;
@property (nonatomic, copy) NSArray<NSString*>* shown;
@property (nonatomic, copy) NSString* current;
@property (nonatomic, strong) NSTableView* table;
@property (nonatomic, strong) NSSearchField* search;
@property (nonatomic, weak) NSPopover* popover;
@property (nonatomic, copy) void (^chosen) (NSString*);
@end

@implementation WuviFontList
- (void) loadView
{
    const CGFloat w = 330, h = 380;
    NSView* v = [[NSView alloc] initWithFrame: NSMakeRect (0, 0, w, h)];
    self.search = [[NSSearchField alloc] initWithFrame: NSMakeRect (10, h - 34, w - 20, 24)];
    self.search.placeholderString = @"Search fonts";
    self.search.delegate = self;
    [v addSubview: self.search];
    NSScrollView* scroll = [[NSScrollView alloc] initWithFrame: NSMakeRect (0, 0, w, h - 42)];
    scroll.hasVerticalScroller = YES;
    scroll.drawsBackground = NO;
    self.table = [[NSTableView alloc] initWithFrame: scroll.bounds];
    NSTableColumn* col = [[NSTableColumn alloc] initWithIdentifier: @"font"];
    col.width = w - 20;
    [self.table addTableColumn: col];
    self.table.headerView = nil;
    self.table.rowHeight = 46;
    self.table.backgroundColor = NSColor.clearColor;
    self.table.dataSource = self;
    self.table.delegate = self;
    self.table.target = self;
    self.table.action = @selector (clicked:);
    scroll.documentView = self.table;
    [v addSubview: scroll];
    self.view = v;
    self.shown = self.all;
}
- (void) viewDidAppear
{
    [self.table reloadData];
    const NSUInteger i = [self.shown indexOfObject: self.current];
    if (i != NSNotFound)
    {
        [self.table selectRowIndexes: [NSIndexSet indexSetWithIndex: i] byExtendingSelection: NO];
        [self.table scrollRowToVisible: (NSInteger) std::min (self.shown.count - 1, (NSUInteger) i + 3)];
        [self.table scrollRowToVisible: (NSInteger) i];
    }
    [self.view.window makeFirstResponder: self.search];
}
- (NSInteger) numberOfRowsInTableView: (NSTableView*) t { return (NSInteger) self.shown.count; }
- (NSView*) tableView: (NSTableView*) t viewForTableColumn: (NSTableColumn*) c row: (NSInteger) row
{
    NSTableCellView* cell = [t makeViewWithIdentifier: @"cell" owner: self];
    NSTextField* name = nil;
    NSTextField* sample = nil;
    if (cell == nil)
    {
        cell = [[NSTableCellView alloc] initWithFrame: NSMakeRect (0, 0, c.width, 46)];
        cell.identifier = @"cell";
        name = [NSTextField labelWithString: @""];
        name.frame = NSMakeRect (6, 28, c.width - 12, 15);
        name.font = [NSFont systemFontOfSize: 10.5];
        name.textColor = NSColor.secondaryLabelColor;
        name.tag = 1;
        sample = [NSTextField labelWithString: @""];
        sample.frame = NSMakeRect (6, 3, c.width - 12, 26);
        sample.lineBreakMode = NSLineBreakByTruncatingTail;
        sample.tag = 2;
        [cell addSubview: name];
        [cell addSubview: sample];
    }
    else
    {
        name = [cell viewWithTag: 1];
        sample = [cell viewWithTag: 2];
    }
    NSString* family = self.shown[(NSUInteger) row];
    name.stringValue = family;
    NSFont* f = [NSFontManager.sharedFontManager fontWithFamily: family traits: 0 weight: 5 size: 19];
    sample.font = f ?: [NSFont systemFontOfSize: 19];
    // Hebrew letters only where the font has them (else the Mac would borrow another font's)
    // (and only if Hebrew is one of the Mac's input languages)
    const bool hebrew = hebrewInput() && f != nil && [f.coveredCharacterSet characterIsMember: 0x05D0];
    sample.stringValue = hebrew ? @"The quick brown fox · אבג 123" : @"The quick brown fox 123";
    return cell;
}
- (void) clicked: (id) sender
{
    const NSInteger row = self.table.clickedRow;
    if (row < 0 || row >= (NSInteger) self.shown.count) return;
    NSString* f = self.shown[(NSUInteger) row];
    if (self.chosen) self.chosen (f);
    [self.popover close];
}
- (void) controlTextDidChange: (NSNotification*) n
{
    NSString* q = self.search.stringValue;
    self.shown = q.length == 0 ? self.all
               : [self.all filteredArrayUsingPredicate: [NSPredicate predicateWithFormat: @"SELF CONTAINS[cd] %@", q]];
    [self.table reloadData];
}
- (BOOL) control: (NSControl*) c textView: (NSTextView*) tv doCommandBySelector: (SEL) command
{
    // Return in the search field: the first font shown
    if (command == @selector (insertNewline:) && self.shown.count > 0)
    {
        if (self.chosen) self.chosen (self.shown.firstObject);
        [self.popover close];
        return YES;
    }
    return NO;
}
@end

// The editor's delegate: the selection changed, Escape
@interface WuviTextDelegate : NSObject <NSTextViewDelegate>
@property (nonatomic) wuvi::TextEditor* owner;
@end

@implementation WuviTextDelegate
- (void) textViewDidChangeSelection: (NSNotification*) n
{
    if (self.owner != nullptr && self.owner->onSelectionChange) self.owner->onSelectionChange();
}
- (void) textDidChange: (NSNotification*) n
{
    if (self.owner != nullptr)
    {
        self.owner->fit();
        if (self.owner->onTextChange) self.owner->onTextChange();
    }
}
- (BOOL) textView: (NSTextView*) view doCommandBySelector: (SEL) command
{
    if (command == @selector (cancelOperation:) && self.owner != nullptr && self.owner->onEscape)
    {
        self.owner->onEscape();
        return YES;
    }
    return NO;
}
@end

namespace wuvi
{
struct TextEditor::Impl
{
    NSView* host = nil;
    NSScrollView* scroll = nil;
    NSTextView* view = nil;
    WuviTextDelegate* delegate = nil;
    std::string family;
    double scale = 1, left = 0, top = 0;
    NSAttributedString* placeholder = nil;   // window points per text pixel; the box's top-left (window, top-left origin)

    NSFont* convert (NSFont* f) const
    {
        if (family.empty()) return f;
        NSFont* g = [NSFontManager.sharedFontManager convertFont: f toFamily: [NSString stringWithUTF8String: family.c_str()]];
        return g ?: f;
    }
    // Something done to every font in the selection (or to what's typed next)
    template <typename F> void eachFont (F change)
    {
        if (view == nil) return;
        NSRange r = view.selectedRange;
        NSTextStorage* ts = view.textStorage;
        if (r.length == 0)
        {
            NSMutableDictionary* t = [view.typingAttributes mutableCopy];
            NSFont* f = t[NSFontAttributeName] ?: [NSFont boldSystemFontOfSize: 120];
            t[NSFontAttributeName] = change (f);
            view.typingAttributes = t;
            return;
        }
        [ts beginEditing];
        [ts enumerateAttribute: NSFontAttributeName inRange: r options: 0 usingBlock: ^(id value, NSRange range, BOOL*) {
            NSFont* f = value ?: [NSFont boldSystemFontOfSize: 120];
            [ts addAttribute: NSFontAttributeName value: change (f) range: range];
        }];
        [ts endEditing];
        [view didChangeText];
    }
    NSFont* fontAtSelection() const
    {
        if (view == nil) return nil;
        const NSRange r = view.selectedRange;
        NSTextStorage* ts = view.textStorage;
        if (r.length > 0 && r.location < ts.length) return [ts attribute: NSFontAttributeName atIndex: r.location effectiveRange: nullptr];
        return view.typingAttributes[NSFontAttributeName];
    }
    bool allHave (NSFontTraitMask trait) const
    {
        if (view == nil) return false;
        const NSRange r = view.selectedRange;
        NSTextStorage* ts = view.textStorage;
        NSFontManager* fm = NSFontManager.sharedFontManager;
        if (r.length == 0)
        {
            NSFont* f = view.typingAttributes[NSFontAttributeName];
            return f != nil && ([fm traitsOfFont: f] & trait) != 0;
        }
        __block bool all = true;
        [ts enumerateAttribute: NSFontAttributeName inRange: r options: 0 usingBlock: ^(id value, NSRange, BOOL* stop) {
            if (value == nil || ([fm traitsOfFont: value] & trait) == 0) { all = false; *stop = YES; }
        }];
        return all;
    }
};

TextEditor::TextEditor() : impl (std::make_unique<Impl>()) {}
TextEditor::~TextEditor() { end(); }

void TextEditor::attach (void* contentView) { impl->host = (__bridge NSView*) contentView; }

bool TextEditor::editing() const { return impl->view != nil; }

void TextEditor::begin (const std::string& rtf, const std::string& family, double x, double y, double w, double h, double scale)
{
    end();
    auto& m = *impl;
    if (m.host == nil) return;
    m.family = family;
    // the text, in its one family
    NSData* data = [NSData dataWithBytes: rtf.data() length: rtf.size()];
    NSMutableAttributedString* s = [[NSMutableAttributedString alloc] initWithRTF: data documentAttributes: nil];
    if (s == nil) s = [[NSMutableAttributedString alloc] initWithString: @"Title"];
    [s enumerateAttribute: NSFontAttributeName inRange: NSMakeRange (0, s.length) options: 0 usingBlock: ^(id value, NSRange range, BOOL*) {
        [s addAttribute: NSFontAttributeName value: m.convert (value ?: [NSFont boldSystemFontOfSize: 120]) range: range];
    }];
    // in window points: room for the text to grow (it isn't wrapped: Enter makes lines)
    const double k = std::max (0.05, scale);
    m.scale = k;
    m.left = x - 20;
    m.top = y - 4;
    const double boxW = std::max (w, 160.0) + 40, boxH = std::max (h, 40.0) + 8;
    NSRect frame = NSMakeRect (x - 20, y - 4, boxW, boxH);
    if (! m.host.isFlipped) frame.origin.y = m.host.bounds.size.height - frame.origin.y - frame.size.height;
    m.scroll = [[NSScrollView alloc] initWithFrame: frame];
    m.scroll.drawsBackground = NO;
    m.scroll.hasVerticalScroller = NO;
    m.scroll.hasHorizontalScroller = NO;
    m.scroll.borderType = NSNoBorder;
    NSTextView* tv = [[WuviTextView alloc] initWithFrame: NSMakeRect (0, 0, boxW, boxH)];
    tv.richText = YES;
    tv.allowsUndo = YES;
    tv.importsGraphics = NO;
    tv.usesFontPanel = NO;
    tv.drawsBackground = YES;
    tv.backgroundColor = [NSColor colorWithWhite: 0.08 alpha: 0.92];
    tv.insertionPointColor = NSColor.whiteColor;
    tv.textContainerInset = NSMakeSize (0, 0);
    tv.textContainer.lineFragmentPadding = 0;
    tv.horizontallyResizable = YES;
    tv.verticallyResizable = YES;
    tv.textContainer.widthTracksTextView = NO;
    tv.textContainer.containerSize = NSMakeSize (1e6, 1e6);
    tv.maxSize = NSMakeSize (1e6, 1e6);
    [tv.textStorage setAttributedString: s];
    // emptied: a grey hint where the text goes, at the text's own size
    {
        NSFont* pf = [s attribute: NSFontAttributeName atIndex: 0 effectiveRange: nullptr] ?: [NSFont boldSystemFontOfSize: 120];
        m.placeholder = [[NSAttributedString alloc] initWithString: @"Insert text here"
                                                       attributes: @{ NSFontAttributeName: pf,
                                                                      NSForegroundColorAttributeName: [NSColor colorWithWhite: 1 alpha: 0.35] }];
        @try { [tv setValue: m.placeholder forKey: @"placeholderAttributedString"]; } @catch (NSException*) {}
    }
    // shot pixels -> window points
    [tv scaleUnitSquareToSize: NSMakeSize (k, k)];
    tv.selectedTextAttributes = @{ NSBackgroundColorAttributeName: [NSColor colorWithRed: 0.18 green: 0.75 blue: 0.65 alpha: 0.6] };
    m.delegate = [WuviTextDelegate new];
    m.delegate.owner = this;
    tv.delegate = m.delegate;
    m.scroll.documentView = tv;
    m.view = tv;
    [m.host addSubview: m.scroll];
    fit();
    [tv selectAll: nil];
    focus();
}

void TextEditor::fit()
{
    auto& m = *impl;
    if (m.view == nil) return;
    [m.view.layoutManager ensureLayoutForTextContainer: m.view.textContainer];
    NSRect used = [m.view.layoutManager usedRectForTextContainer: m.view.textContainer];
    if (m.view.textStorage.length == 0 && m.placeholder != nil) used.size = m.placeholder.size;   // (room for the hint)
    // in window points, with room for the next letters
    const double w = std::max (120.0, used.size.width * m.scale + 60), h = std::max (30.0, used.size.height * m.scale + 8);
    NSRect frame = NSMakeRect (m.left, m.top, w, h);
    if (! m.host.isFlipped) frame.origin.y = m.host.bounds.size.height - m.top - h;
    m.scroll.frame = frame;
    [m.view setFrameSize: NSMakeSize (w, h)];
    [m.view setBoundsSize: NSMakeSize (w / m.scale, h / m.scale)];
}

void TextEditor::focus()
{
    if (impl->view != nil) [impl->view.window makeFirstResponder: impl->view];
}

std::string TextEditor::rtf() const
{
    if (impl->view == nil) return {};
    NSTextStorage* ts = impl->view.textStorage;
    NSData* d = [ts RTFFromRange: NSMakeRange (0, ts.length) documentAttributes: @{ NSDocumentTypeDocumentAttribute: NSRTFTextDocumentType }];
    return d != nil ? std::string ((const char*) d.bytes, d.length) : std::string();
}

void TextEditor::end()
{
    auto& m = *impl;
    if (m.view == nil) return;
    NSWindow* w = m.view.window;
    m.view.delegate = nil;
    m.delegate.owner = nullptr;
    [m.scroll removeFromSuperview];
    m.scroll = nil;
    m.view = nil;
    m.delegate = nil;
    if (w != nil && m.host != nil) [w makeFirstResponder: m.host];
}

void TextEditor::toggleBold()
{
    const bool on = impl->allHave (NSBoldFontMask);
    NSFontManager* fm = NSFontManager.sharedFontManager;
    impl->eachFont ([&] (NSFont* f) { return on ? [fm convertFont: f toNotHaveTrait: NSBoldFontMask] : [fm convertFont: f toHaveTrait: NSBoldFontMask]; });
    focus();
}

void TextEditor::toggleItalic()
{
    const bool on = impl->allHave (NSItalicFontMask);
    NSFontManager* fm = NSFontManager.sharedFontManager;
    impl->eachFont ([&] (NSFont* f) { return on ? [fm convertFont: f toNotHaveTrait: NSItalicFontMask] : [fm convertFont: f toHaveTrait: NSItalicFontMask]; });
    focus();
}

void TextEditor::setSize (double px)
{
    NSFontManager* fm = NSFontManager.sharedFontManager;
    impl->eachFont ([&] (NSFont* f) { return [fm convertFont: f toSize: std::clamp (px, 6.0, 1000.0)]; });
    focus();
}

void TextEditor::setFamily (const std::string& family)
{
    auto& m = *impl;
    m.family = family;
    if (m.view == nil) return;
    // the whole text (one family per text element), each run keeping its bold / italic / size
    NSTextStorage* ts = m.view.textStorage;
    [ts beginEditing];
    [ts enumerateAttribute: NSFontAttributeName inRange: NSMakeRange (0, ts.length) options: 0 usingBlock: ^(id value, NSRange range, BOOL*) {
        [ts addAttribute: NSFontAttributeName value: m.convert (value ?: [NSFont boldSystemFontOfSize: 120]) range: range];
    }];
    [ts endEditing];
    NSMutableDictionary* t = [m.view.typingAttributes mutableCopy];
    if (NSFont* f = t[NSFontAttributeName]) t[NSFontAttributeName] = m.convert (f);
    m.view.typingAttributes = t;
    [m.view didChangeText];
    focus();
}

std::string TextEditor::family() const { return impl->family; }

namespace
{
// Each paragraph the selection touches (and what's typed next): its style, changed
void eachParagraph (NSTextView* view, void (^change) (NSMutableParagraphStyle*))
{
    if (view == nil) return;
    NSTextStorage* ts = view.textStorage;
    const NSRange r = [ts.string paragraphRangeForRange: view.selectedRange];
    [ts beginEditing];
    if (r.length > 0)
        [ts enumerateAttribute: NSParagraphStyleAttributeName inRange: r options: 0 usingBlock: ^(id value, NSRange range, BOOL*) {
            NSMutableParagraphStyle* p = [(value ?: NSParagraphStyle.defaultParagraphStyle) mutableCopy];
            change (p);
            [ts addAttribute: NSParagraphStyleAttributeName value: p range: range];
        }];
    [ts endEditing];
    NSMutableDictionary* t = [view.typingAttributes mutableCopy];
    NSMutableParagraphStyle* p = [(t[NSParagraphStyleAttributeName] ?: NSParagraphStyle.defaultParagraphStyle) mutableCopy];
    change (p);
    t[NSParagraphStyleAttributeName] = p;
    view.typingAttributes = t;
    [view didChangeText];
}
} // namespace

void TextEditor::setAlignment (int a)
{
    const NSTextAlignment al = a == 0 ? NSTextAlignmentLeft : a == 2 ? NSTextAlignmentRight : NSTextAlignmentCenter;
    eachParagraph (impl->view, ^(NSMutableParagraphStyle* p) { p.alignment = al; });
    focus();
}

void TextEditor::setRightToLeft (bool rtl)
{
    // the direction letters run in (Hebrew, Arabic), not where the line sits: the alignment stays as chosen
    const NSWritingDirection d = rtl ? NSWritingDirectionRightToLeft : NSWritingDirectionLeftToRight;
    eachParagraph (impl->view, ^(NSMutableParagraphStyle* p) {
        // (left / right alignment in a right-to-left paragraph mean the same sides: natural alignment would flip them)
        p.baseWritingDirection = d;
    });
    focus();
}

void TextEditor::setColour (double r, double g, double b, double a)
{
    auto& m = *impl;
    if (m.view == nil) return;
    NSColor* c = [NSColor colorWithSRGBRed: r green: g blue: b alpha: a];
    const NSRange sel = m.view.selectedRange;
    if (sel.length > 0)
    {
        [m.view.textStorage addAttribute: NSForegroundColorAttributeName value: c range: sel];
        [m.view didChangeText];
    }
    NSMutableDictionary* t = [m.view.typingAttributes mutableCopy];
    t[NSForegroundColorAttributeName] = c;
    m.view.typingAttributes = t;
    focus();
}

void TextEditor::setBackdrop (bool on, double r, double g, double b, double a)
{
    if (impl->view == nil) return;
    impl->view.backgroundColor = on ? [NSColor colorWithSRGBRed: r green: g blue: b alpha: a] : [NSColor colorWithWhite: 0.08 alpha: 0.92];
}

TextEditor::State TextEditor::selection() const
{
    State s;
    auto& m = *impl;
    if (NSFont* f = m.fontAtSelection()) s.size = f.pointSize;
    s.bold = m.allHave (NSBoldFontMask);
    s.italic = m.allHave (NSItalicFontMask);
    if (m.view == nil) return s;
    NSTextStorage* ts = m.view.textStorage;
    const NSRange sel = m.view.selectedRange;
    NSDictionary* at = sel.length > 0 && sel.location < ts.length ? [ts attributesAtIndex: sel.location effectiveRange: nullptr]
                     : sel.location > 0 && sel.location <= ts.length ? [ts attributesAtIndex: sel.location - 1 effectiveRange: nullptr]
                     : m.view.typingAttributes;
    if (NSParagraphStyle* p = at[NSParagraphStyleAttributeName])
    {
        s.alignment = p.alignment == NSTextAlignmentLeft ? 0 : p.alignment == NSTextAlignmentRight ? 2 : 1;
        s.rightToLeft = p.baseWritingDirection == NSWritingDirectionRightToLeft;
    }
    if (NSColor* c = [at[NSForegroundColorAttributeName] colorUsingColorSpace: NSColorSpace.sRGBColorSpace])
    {
        s.r = c.redComponent; s.g = c.greenComponent; s.b = c.blueComponent; s.a = c.alphaComponent;
    }
    return s;
}

void TextEditor::pickColourOnScreen (std::function<void (bool, double, double, double)> done)
{
    auto cb = std::make_shared<std::function<void (bool, double, double, double)>> (std::move (done));
    static NSColorSampler* sampler = nil;   // (kept while it shows)
    sampler = [NSColorSampler new];
    [sampler showSamplerWithSelectionHandler: ^(NSColor* picked) {
        NSColor* c = [picked colorUsingColorSpace: NSColorSpace.sRGBColorSpace];
        dispatch_async (dispatch_get_main_queue(), ^{
            if (c == nil) (*cb) (false, 0, 0, 0);
            else (*cb) (true, c.redComponent, c.greenComponent, c.blueComponent);
        });
    }];
}

void TextEditor::popUpMenu (const std::vector<std::string>& items, int checked, double x, double y, std::function<void (int)> done)
{
    NSView* host = impl->host;
    if (host == nil) return;
    NSMenu* menu = [[NSMenu alloc] initWithTitle: @""];
    menu.autoenablesItems = NO;
    WuviMenuTarget* target = [WuviMenuTarget new];
    target.chosen = -1;
    NSMenuItem* checkedItem = nil;
    for (size_t i = 0; i < items.size(); ++i)
    {
        NSMenuItem* it = [[NSMenuItem alloc] initWithTitle: [NSString stringWithUTF8String: items[i].c_str()] action: @selector (pick:) keyEquivalent: @""];
        it.target = target;
        it.tag = (NSInteger) i;
        if ((int) i == checked) { it.state = NSControlStateValueOn; checkedItem = it; }
        [menu addItem: it];
    }
    NSPoint at = NSMakePoint (x, host.isFlipped ? y : host.bounds.size.height - y);
    // (runs until the menu closes)
    [menu popUpMenuPositioningItem: checkedItem atLocation: at inView: host];
    if (target.chosen >= 0 && done) done ((int) target.chosen);
    focus();
}

void TextEditor::showFontList (double x, double y, double w, double h, const std::string& current, std::function<void (std::string)> done)
{
    NSView* host = impl->host;
    if (host == nil) return;
    static NSPopover* popover = nil;   // (one at a time; kept while it shows)
    if (popover.shown) [popover close];
    WuviFontList* list = [WuviFontList new];
    NSMutableArray* all = [NSMutableArray array];
    for (const auto& f : families()) [all addObject: [NSString stringWithUTF8String: f.c_str()]];
    list.all = all;
    list.current = [NSString stringWithUTF8String: current.c_str()];
    auto cb = std::make_shared<std::function<void (std::string)>> (std::move (done));
    list.chosen = ^(NSString* f) { if (*cb) (*cb) (f.UTF8String); };
    popover = [NSPopover new];
    popover.contentViewController = list;
    popover.behavior = NSPopoverBehaviorTransient;
    popover.animates = NO;
    list.popover = popover;
    NSRect at = NSMakeRect (x, y, w, h);
    if (! host.isFlipped) at.origin.y = host.bounds.size.height - y - h;
    // under the button (macOS puts it above if there's no room below)
    [popover showRelativeToRect: at ofView: host preferredEdge: host.isFlipped ? NSRectEdgeMaxY : NSRectEdgeMinY];
}

std::vector<std::string> TextEditor::families()
{
    std::vector<std::string> out;
    for (NSString* f in NSFontManager.sharedFontManager.availableFontFamilies)
        if (! [f hasPrefix: @"."]) out.push_back (f.UTF8String);
    std::sort (out.begin(), out.end());
    return out;
}
} // namespace wuvi
