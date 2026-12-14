#include "FileDialogs.h"
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <eacp/Core/App/App.h>

namespace wuvi::ui
{
namespace
{
int openCount = 0;

NSArray<UTType*>* typesFor (const std::vector<std::string>& extensions)
{
    NSMutableArray<UTType*>* types = [NSMutableArray array];
    for (const auto& e : extensions)
        if (UTType* t = [UTType typeWithFilenameExtension:[NSString stringWithUTF8String:e.c_str()]]) [types addObject:t];
    return types;
}

std::filesystem::path pathOf (NSURL* url) { return std::filesystem::path ([[url path] UTF8String]); }
} // namespace

bool chooserOpen() { return openCount > 0; }

} // namespace wuvi::ui

// The "open documents" Apple event (kAEOpenDocuments): its list of files, handed to the app's handler
@interface WuviOpenDocuments : NSObject
@property (nonatomic) std::shared_ptr<wuvi::ui::PathsChosen> handler;
- (void)open:(NSAppleEventDescriptor*)event withReply:(NSAppleEventDescriptor*)reply;
@end

@implementation WuviOpenDocuments
- (void)open:(NSAppleEventDescriptor*)event withReply:(NSAppleEventDescriptor*)reply
{
    (void) reply;
    std::vector<std::filesystem::path> files;
    NSAppleEventDescriptor* list = [event paramDescriptorForKeyword:keyDirectObject];
    for (NSInteger i = 1; i <= [list numberOfItems]; ++i)
    {
        NSAppleEventDescriptor* item = [[list descriptorAtIndex:i] coerceToDescriptorType:typeFileURL];
        if (item == nil) continue;
        NSURL* url = [NSURL URLWithString:[[NSString alloc] initWithData:[item data] encoding:NSUTF8StringEncoding]];
        if (url != nil && [url isFileURL]) files.push_back ([[url path] UTF8String]);
    }
    if (_handler != nullptr && *_handler) (*_handler) (std::move (files));
}
@end

namespace wuvi::ui
{
void onOpenDocuments (PathsChosen handler)
{
    static WuviOpenDocuments* target = [[WuviOpenDocuments alloc] init];
    target.handler = std::make_shared<PathsChosen> (std::move (handler));
    [[NSAppleEventManager sharedAppleEventManager] setEventHandler:target andSelector:@selector(open:withReply:)
                                                     forEventClass:kCoreEventClass andEventID:kAEOpenDocuments];
}

bool moveToTrash (const std::filesystem::path& p)
{
    NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:p.c_str()]];
    return [[NSFileManager defaultManager] trashItemAtURL:url resultingItemURL:nil error:nil];
}

void chooseToOpen (const OpenSpec& spec, PathsChosen done)
{
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    if (! spec.title.empty()) [panel setMessage:[NSString stringWithUTF8String:spec.title.c_str()]];
    [panel setCanChooseFiles:! spec.folders];
    [panel setCanChooseDirectories:spec.folders];
    [panel setCanCreateDirectories:spec.folders];
    [panel setAllowsMultipleSelection:spec.multiple];
    if (! spec.extensions.empty() && ! spec.folders) [panel setAllowedContentTypes:typesFor (spec.extensions)];
    if (! spec.startIn.empty())
        [panel setDirectoryURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:spec.startIn.c_str()] isDirectory:YES]];
    ++openCount;
    auto callback = std::make_shared<PathsChosen> (std::move (done));
    [panel beginWithCompletionHandler:^(NSModalResponse result) {
        --openCount;
        std::vector<std::filesystem::path> chosen;
        if (result == NSModalResponseOK)
            for (NSURL* u in [panel URLs]) chosen.push_back (pathOf (u));
        (*callback) (std::move (chosen));
    }];
}

void chooseToSave (const SaveSpec& spec, PathsChosen done)
{
    // eacp's own save panel (1.0.1): modeless, asks before replacing a file, "New Folder" on
    eacp::Apps::FileSaveOptions o;
    o.title = spec.title;
    o.suggestedName = spec.suggestedName;
    o.initialDirectory = spec.startIn.string();
    for (const auto& e : spec.extensions) o.allowedExtensions.push_back (e);
    ++openCount;
    eacp::Apps::chooseSaveFileAsync (o, [done = std::move (done)] (const std::optional<std::string>& chosen)
    {
        --openCount;
        std::vector<std::filesystem::path> paths;
        if (chosen) paths.push_back (std::filesystem::path (*chosen));
        done (std::move (paths));
    });
}
} // namespace wuvi::ui
