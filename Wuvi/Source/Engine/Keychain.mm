#include "Keychain.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <map>

namespace wuvi::keychain
{
namespace
{
NSString* const service = @"Wuvi stream key";
NSMutableDictionary* query (const std::string& account)
{
    return [@{ (id) kSecClass: (id) kSecClassGenericPassword, (id) kSecAttrService: service,
               (id) kSecAttrAccount: [NSString stringWithUTF8String: account.c_str()] } mutableCopy];
}
std::map<std::string, std::string> known;   // (the keys set or read in this run)
bool memoryOnly = false;
std::string endOf (const std::string& key) { return key.size() > 8 ? key.substr (key.size() - 4) : std::string(); }
} // namespace

void useMemoryOnly() { memoryOnly = true; }

Saved savedKey (const std::string& presetId)
{
    if (const auto it = known.find (presetId); it != known.end()) return { true, endOf (it->second) };
    if (memoryOnly) return {};
    auto q = query (presetId);
    q[(id) kSecReturnAttributes] = @YES;   // (its attributes only: not the key, so macOS doesn't ask)
    q[(id) kSecMatchLimit] = (id) kSecMatchLimitOne;
    CFTypeRef result = nullptr;
    if (SecItemCopyMatching ((__bridge CFDictionaryRef) q, &result) != errSecSuccess || result == nullptr) return {};
    NSDictionary* item = (__bridge_transfer NSDictionary*) result;
    NSString* end = item[(id) kSecAttrComment];
    return { true, end != nil ? std::string (end.UTF8String) : std::string() };
}

std::string streamKey (const std::string& presetId)
{
    if (const auto it = known.find (presetId); it != known.end()) return it->second;
    if (memoryOnly) return {};
    auto q = query (presetId);
    q[(id) kSecReturnData] = @YES;
    q[(id) kSecMatchLimit] = (id) kSecMatchLimitOne;
    CFTypeRef result = nullptr;
    if (SecItemCopyMatching ((__bridge CFDictionaryRef) q, &result) != errSecSuccess || result == nullptr) return {};
    NSData* data = (__bridge_transfer NSData*) result;
    return known[presetId] = std::string ((const char*) data.bytes, data.length);
}

bool setStreamKey (const std::string& presetId, const std::string& key)
{
    known.erase (presetId);
    if (! key.empty()) known[presetId] = key;
    if (memoryOnly) return true;
    auto q = query (presetId);
    SecItemDelete ((__bridge CFDictionaryRef) q);
    if (key.empty()) return true;
    q[(id) kSecValueData] = [NSData dataWithBytes: key.data() length: key.size()];
    q[(id) kSecAttrLabel] = @"Wuvi stream key";
    q[(id) kSecAttrComment] = [NSString stringWithUTF8String: endOf (key).c_str()];
    return SecItemAdd ((__bridge CFDictionaryRef) q, nullptr) == errSecSuccess;
}
} // namespace wuvi::keychain
