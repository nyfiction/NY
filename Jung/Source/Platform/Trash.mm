// Moving a file to the Finder's Trash, for Jung's plain C++ code (1.0.1): it can be put back.
#include "../Text.h"
#import <Foundation/Foundation.h>

namespace jung::platform
{
bool moveToTrash (const std::filesystem::path& p)
{
    @autoreleasepool
    {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:p.string().c_str()]];
        return [[NSFileManager defaultManager] trashItemAtURL:url resultingItemURL:nil error:nil];
    }
}
} // namespace jung::platform
