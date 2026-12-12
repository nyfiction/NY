#include "Trash.h"
#import <Foundation/Foundation.h>

namespace sc
{
bool moveToTrash (const std::filesystem::path& p)
{
    @autoreleasepool
    {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:p.string().c_str()]];
        return [[NSFileManager defaultManager] trashItemAtURL:url resultingItemURL:nil error:nil];
    }
}
} // namespace sc
