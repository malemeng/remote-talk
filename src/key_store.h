#pragma once
#include "mimo.h"
#include <string>

namespace rt {
// Only Remote Talk's own, user-entered MiMo API keys. No system credential enumeration.
class KeyStore {
    std::wstring folder;
    std::wstring filename(Region region) const;
public:
#ifdef RT_TEST
    explicit KeyStore(const std::wstring& testFolder) : folder(testFolder) {}
#else
    KeyStore();
#endif
    bool exists(Region region) const;
    Region recent() const;
    bool save(Region region,std::wstring_view key) const;
    bool load(Region region,std::wstring& key) const;
    bool forget(Region region) const;
};
}