#include "ReconnectToken.hpp"
#include <array>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <wincred.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonHMAC.h>
#include <Security/Security.h>
#else
#include <openssl/hmac.h>
#include <openssl/rand.h>
#endif

namespace lan
{
namespace
{
using Bytes = std::array<unsigned char, 32>;
constexpr char digits[] = "0123456789abcdef";
std::string hex(const Bytes& bytes)
{
    std::string result;
    for (auto byte : bytes)
    {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}
}

bool validToken(const std::string& value)
{
    return value.size() == 64 && value.find_first_not_of(digits) == std::string::npos;
}

std::string randomToken()
{
    Bytes bytes{};
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, bytes.data(), 32, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return {};
#elif defined(__APPLE__)
    if (SecRandomCopyBytes(kSecRandomDefault, bytes.size(), bytes.data()) != errSecSuccess) return {};
#else
    if (RAND_bytes(bytes.data(), 32) != 1) return {};
#endif
    return hex(bytes);
}

std::string proof(const std::string& key, const std::string& challenge)
{
    if (!validToken(key)) return {};
    Bytes result{};
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm{};
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0)
        return {};
    const auto data = [](const std::string& s) { return reinterpret_cast<PUCHAR>(const_cast<char*>(s.data())); };
    const auto status = BCryptHash(algorithm, data(key), 64, data(challenge),
                                   static_cast<ULONG>(challenge.size()), result.data(), 32);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) return {};
#elif defined(__APPLE__)
    CCHmac(kCCHmacAlgSHA256, key.data(), key.size(), challenge.data(), challenge.size(), result.data());
#else
    if (!HMAC(EVP_sha256(), key.data(), 64, reinterpret_cast<const unsigned char*>(challenge.data()),
              challenge.size(), result.data(), nullptr)) return {};
#endif
    return hex(result);
}

bool matches(const std::string& expected, const std::string& received)
{
    if (expected.size() != 64 || received.size() != 64) return false;
    unsigned diff = 0;
    for (std::size_t i = 0; i < 64; ++i) diff |= expected[i] ^ received[i];
    return diff == 0;
}

#ifdef _WIN32
constexpr wchar_t target[] = L"Starfarers2D/CSF24/LastLobby";
std::string loadTicket()
{
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &credential)) return {};
    std::string value(reinterpret_cast<char*>(credential->CredentialBlob), credential->CredentialBlobSize);
    CredFree(credential);
    return value;
}
bool saveTicket(const std::string& value)
{
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<wchar_t*>(target);
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.CredentialBlobSize = static_cast<DWORD>(value.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(value.data()));
    return CredWriteW(&credential, 0) != 0;
}
#elif defined(__APPLE__)
namespace
{
CFMutableDictionaryRef ticketQuery()
{
    auto q = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(q, kSecAttrService, CFSTR("Starfarers2D.CSF24"));
    CFDictionarySetValue(q, kSecAttrAccount, CFSTR("LastLobby"));
    return q;
}
}
std::string loadTicket()
{
    auto q = ticketQuery();
    CFDictionarySetValue(q, kSecReturnData, kCFBooleanTrue);
    CFTypeRef item = nullptr;
    const auto status = SecItemCopyMatching(q, &item);
    CFRelease(q);
    if (status != errSecSuccess) return {};
    auto data = static_cast<CFDataRef>(item);
    std::string value(reinterpret_cast<const char*>(CFDataGetBytePtr(data)), CFDataGetLength(data));
    CFRelease(item);
    return value;
}
bool saveTicket(const std::string& value)
{
    auto q = ticketQuery();
    auto data = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(value.data()), value.size());
    CFDictionarySetValue(q, kSecValueData, data);
    CFDictionarySetValue(q, kSecAttrAccessible, kSecAttrAccessibleWhenUnlockedThisDeviceOnly);
    auto status = SecItemAdd(q, nullptr);
    if (status == errSecDuplicateItem)
    {
        auto selector = ticketQuery();
        CFDictionaryRemoveValue(q, kSecClass);
        status = SecItemUpdate(selector, q);
        CFRelease(selector);
    }
    CFRelease(data);
    CFRelease(q);
    return status == errSecSuccess;
}
#else
std::string loadTicket() { return {}; }
bool saveTicket(const std::string&) { return false; }
#endif
}
